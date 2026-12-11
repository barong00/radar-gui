#include "core/Tracker.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace radar {

const char* toString(TrackStatus s) {
    switch (s) {
        case TrackStatus::Tentative: return "Tentative";
        case TrackStatus::Confirmed: return "Confirmed";
        case TrackStatus::Coasting:  return "Coasting";
    }
    return "?";
}

bool Track::isEmergency() const {
    return squawk && (*squawk == 7500 || *squawk == 7600 || *squawk == 7700);
}

namespace {

// Identity implied by IFF alone, used whenever the operator has not
// overridden it. Hostile is never assigned automatically.
Identity automaticIdentity(const Track& t) {
    if (t.mode5Seen) {
        return Identity::Friend;
    }
    return t.squawk ? Identity::Neutral : Identity::Unknown;
}

}  // namespace

Tracker::Tracker(TrackerParams params) : params_(params) {}

void Tracker::reset() {
    tracks_.clear();
    nextInternalId_ = 1;
    nextTrackNumber_ = 1;
}

const Track* Tracker::findByTrackNumber(int trackNumber) const {
    auto it = std::find_if(tracks_.begin(), tracks_.end(), [trackNumber](const Track& t) {
        return t.trackNumber == trackNumber && t.isDisplayed();
    });
    return it == tracks_.end() ? nullptr : &*it;
}

bool Tracker::setManualIdentity(int trackNumber, std::optional<Identity> identity) {
    for (auto& t : tracks_) {
        if (t.trackNumber == trackNumber && t.isDisplayed()) {
            t.identityManual = identity.has_value();
            t.identity = identity ? *identity : automaticIdentity(t);
            return true;
        }
    }
    return false;
}

double Tracker::gateFor(const Track& t, double dt_s) const {
    if (t.hits < 2) {
        // No velocity yet: anything the target could have flown to.
        return params_.maxTargetSpeed_mps * dt_s + params_.gateBase_m;
    }
    return params_.gateBase_m + 0.5 * params_.maxAcceleration_mps2 * dt_s * dt_s;
}

double Tracker::measurementSigma_m(double range_m) const {
    // Bearing error turns into a cross-range error that grows with range.
    const double crossRange = range_m * params_.bearingSigma_deg * 3.14159265358979323846 / 180.0;
    return std::hypot(params_.rangeSigma_m, crossRange);
}

int Tracker::hitsRequiredToConfirm(const Track& t) const {
    return t.position.norm() < params_.clutterZoneRange_m ? params_.hitsToConfirmInClutterZone
                                                         : params_.hitsToConfirm;
}

void Tracker::process(const SweepData& sweep) {
    const double minInterval = params_.minUpdateIntervalScans * params_.scanPeriod_s;

    // Candidate (track, plot) pairs inside the gate. Confirmed tracks get
    // first pick so a clutter-born tentative track cannot steal their plot.
    struct Candidate {
        int priority;
        double distance;
        std::size_t track;
        std::size_t plot;
    };
    std::vector<Candidate> candidates;

    for (std::size_t ti = 0; ti < tracks_.size(); ++ti) {
        const Track& t = tracks_[ti];
        for (std::size_t pi = 0; pi < sweep.plots.size(); ++pi) {
            const Plot& p = sweep.plots[pi];
            const double dt = p.time_s - t.lastUpdate_s;
            if (dt < minInterval) {
                continue;
            }
            const Vec2 predicted = t.hits >= 2 ? t.predict(p.time_s) : t.position;
            const double d = (p.position - predicted).norm();
            if (d < gateFor(t, dt)) {
                candidates.push_back({t.isDisplayed() ? 0 : 1, d, ti, pi});
            }
        }
    }

    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        return std::tie(a.priority, a.distance) < std::tie(b.priority, b.distance);
    });

    std::vector<bool> trackUsed(tracks_.size(), false);
    std::vector<bool> plotUsed(sweep.plots.size(), false);
    for (const auto& c : candidates) {
        if (trackUsed[c.track] || plotUsed[c.plot]) {
            continue;
        }
        trackUsed[c.track] = true;
        plotUsed[c.plot] = true;
        update(tracks_[c.track], sweep.plots[c.plot]);
    }

    for (std::size_t pi = 0; pi < sweep.plots.size(); ++pi) {
        if (!plotUsed[pi]) {
            startTentative(sweep.plots[pi]);
        }
    }

    maintain(sweep.endTime_s);
}

void Tracker::update(Track& t, const Plot& plot) {
    const double dt = plot.time_s - t.lastUpdate_s;

    if (t.hits == 1) {
        // Two-point initialisation of velocity.
        t.velocity = (plot.position - t.position) * (1.0 / dt);
        t.position = plot.position;
    } else {
        // Alpha-beta update. Gains start from the expanding-memory values
        // (equivalent to a least-squares fit over the first k plots) and
        // settle to the steady-state gains; a detected manoeuvre raises them.
        const Vec2 predicted = t.predict(plot.time_s);
        const Vec2 residual = plot.position - predicted;
        const double noise = measurementSigma_m(plot.polar.range_m);
        const double threshold =
            std::max(params_.manoeuvreMinResidual_m, params_.manoeuvreSigmas * noise);
        t.largeResiduals = residual.norm() > threshold ? t.largeResiduals + 1 : 0;
        if (t.isDisplayed() && t.largeResiduals >= params_.manoeuvreConfirmUpdates) {
            t.manoeuvreUpdatesLeft = params_.manoeuvreHoldUpdates;
        }

        const double k = static_cast<double>(t.hits + 1);
        double alpha = std::max(params_.alpha, 2.0 * (2.0 * k - 1.0) / (k * (k + 1.0)));
        double beta = std::max(params_.beta, 6.0 / (k * (k + 1.0)));
        if (t.manoeuvreUpdatesLeft > 0) {
            alpha = std::max(alpha, params_.manoeuvreAlpha);
            beta = std::max(beta, params_.manoeuvreBeta);
            --t.manoeuvreUpdatesLeft;
        }

        t.position = predicted + residual * alpha;
        t.velocity += residual * (beta / dt);
    }

    t.lastUpdate_s = plot.time_s;
    t.rcs_dbsm = plot.rcs_dbsm;
    ++t.hits;
    applyIff(t, plot);

    t.history.push_back(t.position);
    while (t.history.size() > params_.historyLength) {
        t.history.pop_front();
    }

    if (t.status == TrackStatus::Tentative && t.hits >= hitsRequiredToConfirm(t)) {
        t.trackNumber = nextTrackNumber_;
        nextTrackNumber_ = nextTrackNumber_ % 9999 + 1;  // 4-digit track numbers
        t.status = TrackStatus::Confirmed;
    }
}

void Tracker::applyIff(Track& t, const Plot& plot) {
    if (!plot.iff) {
        return;
    }
    const IffReply& r = *plot.iff;
    if (r.mode3a) {
        t.squawk = r.mode3a;
    }
    if (r.altitude_ft) {
        t.altitude_ft = r.altitude_ft;
    }
    t.mode5Seen = t.mode5Seen || r.mode5Valid;
    if (!t.identityManual) {
        t.identity = automaticIdentity(t);
    }
}

void Tracker::startTentative(const Plot& plot) {
    Track t;
    t.internalId = nextInternalId_++;
    t.position = plot.position;
    t.created_s = plot.time_s;
    t.lastUpdate_s = plot.time_s;
    t.hits = 1;
    t.rcs_dbsm = plot.rcs_dbsm;
    applyIff(t, plot);
    t.history.push_back(plot.position);
    tracks_.push_back(std::move(t));
}

void Tracker::maintain(double now_s) {
    const double T = params_.scanPeriod_s;
    tracks_.erase(std::remove_if(tracks_.begin(), tracks_.end(),
                                 [&](const Track& t) {
                                     const double age = now_s - t.lastUpdate_s;
                                     const double limit = t.isDisplayed()
                                                              ? params_.dropConfirmedAfterScans
                                                              : params_.dropTentativeAfterScans;
                                     return age > limit * T;
                                 }),
                  tracks_.end());

    for (auto& t : tracks_) {
        if (!t.isDisplayed()) {
            continue;
        }
        const double age = now_s - t.lastUpdate_s;
        t.status = age > params_.coastAfterScans * T ? TrackStatus::Coasting
                                                      : TrackStatus::Confirmed;
    }
}

}  // namespace radar
