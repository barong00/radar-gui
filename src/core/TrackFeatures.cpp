#include "core/TrackFeatures.h"

#include <algorithm>
#include <cmath>

namespace radar {

namespace {

constexpr double kMinSpeedForHeading_mps = 5.0;  // below this, heading is noise

double mean(const std::vector<double>& v) {
    double sum = 0.0;
    for (double x : v) {
        sum += x;
    }
    return v.empty() ? 0.0 : sum / static_cast<double>(v.size());
}

double standardDeviation(const std::vector<double>& v) {
    if (v.size() < 2) {
        return 0.0;
    }
    const double m = mean(v);
    double sum = 0.0;
    for (double x : v) {
        sum += (x - m) * (x - m);
    }
    return std::sqrt(sum / static_cast<double>(v.size() - 1));
}

}  // namespace

FeatureVector computeFeatures(const std::deque<FeatureSample>& samples) {
    std::vector<double> speeds;
    std::vector<double> rcs;
    std::vector<double> turnRates;
    double accelMax = 0.0;
    std::optional<double> altitude;

    for (std::size_t i = 0; i < samples.size(); ++i) {
        const FeatureSample& s = samples[i];
        speeds.push_back(s.velocity.norm());
        rcs.push_back(s.rcs_dbsm);
        if (s.altitude_ft) {
            altitude = s.altitude_ft;
        }
        if (i == 0) {
            continue;
        }
        const FeatureSample& prev = samples[i - 1];
        const double dt = s.time_s - prev.time_s;
        if (dt <= 0.0) {
            continue;
        }
        accelMax = std::max(accelMax, (s.velocity - prev.velocity).norm() / dt);
        if (s.velocity.norm() > kMinSpeedForHeading_mps &&
            prev.velocity.norm() > kMinSpeedForHeading_mps) {
            turnRates.push_back(
                std::abs(bearingDifference(headingOf(s.velocity), headingOf(prev.velocity))) / dt);
        }
    }

    return {mean(speeds),
            standardDeviation(speeds),
            accelMax,
            mean(turnRates),
            altitude.value_or(0.0),
            altitude ? 1.0 : 0.0,
            mean(rcs),
            standardDeviation(rcs),
            static_cast<double>(samples.size())};
}

FeatureExtractor::Changes FeatureExtractor::observe(const std::vector<Track>& tracks) {
    Changes changes;
    for (auto it = tracks_.begin(); it != tracks_.end();) {
        const int id = it->first;
        const bool exists = std::any_of(tracks.begin(), tracks.end(), [id](const Track& t) {
            return t.internalId == id && t.isDisplayed();
        });
        if (exists) {
            ++it;
        } else {
            changes.removed.push_back(id);
            it = tracks_.erase(it);
        }
    }

    for (const Track& t : tracks) {
        if (!t.isDisplayed()) {
            continue;
        }
        History& h = tracks_[t.internalId];
        if (!h.samples.empty() && h.lastUpdate_s == t.lastUpdate_s) {
            continue;  // no new measurement
        }
        h.lastUpdate_s = t.lastUpdate_s;
        h.samples.push_back({t.lastUpdate_s, t.velocity, t.altitude_ft, t.rcs_dbsm});
        while (h.samples.size() > kWindow) {
            h.samples.pop_front();
        }
        if (h.samples.size() >= kMinSamples) {
            changes.updated.push_back(t.internalId);
        }
    }
    return changes;
}

std::optional<FeatureVector> FeatureExtractor::features(int internalId) const {
    const auto it = tracks_.find(internalId);
    if (it == tracks_.end() || it->second.samples.size() < kMinSamples) {
        return std::nullopt;
    }
    return computeFeatures(it->second.samples);
}

}  // namespace radar
