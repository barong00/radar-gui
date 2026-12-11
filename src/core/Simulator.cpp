#include "core/Simulator.h"

#include <algorithm>
#include <cmath>

#include "core/Units.h"

namespace radar {

double signalToNoise_db(const RadarParams& p, double range_m, double rcs_m2) {
    const double r = std::max(range_m, 1.0);
    const double rcs = std::max(rcs_m2, 1e-6);
    return p.referenceSnr_db + 10.0 * std::log10(rcs) - 40.0 * std::log10(r / p.referenceRange_m);
}

double detectionProbability(const RadarParams& p, double range_m, double rcs_m2) {
    const double snr = signalToNoise_db(p, range_m, rcs_m2);
    return 1.0 / (1.0 + std::exp(-(snr - p.detectionThreshold_db) / p.pdSlope_db));
}

double radarHorizon_m(double antennaHeight_m, double targetHeight_m) {
    const double ha = std::max(antennaHeight_m, 0.0);
    const double ht = std::max(targetHeight_m, 0.0);
    return 4'120.0 * (std::sqrt(ha) + std::sqrt(ht));
}

double radialSpeed(Vec2 position, Vec2 velocity) {
    const double r = position.norm();
    if (r < 1e-9) {
        return 0.0;
    }
    return (position.x * velocity.x + position.y * velocity.y) / r;
}

Simulator::Simulator(RadarParams params, Scenario scenario, std::uint32_t seed)
    : params_(params),
      active_(params),
      calibratedReferenceSnr_db_(params.referenceSnr_db),
      scenario_(std::move(scenario)),
      rng_(seed),
      fluctuationRng_(seed ^ 0x9E3779B9u) {
    status_.settings = {RadarMode::Operate, params_.rotationPeriod_s, params_.maxRange_m};
    for (const auto& spec : scenario_.targets) {
        spawn(spec);
    }
    maintainTraffic();
}

SensorCapabilities Simulator::capabilities() const {
    SensorCapabilities c;
    for (double factor : {1.5, 1.0, 0.75, 0.5}) {  // 10, 15, 20 and 30 rpm
        c.rotationPeriods_s.push_back(params_.rotationPeriod_s * factor);
    }
    for (double nm : {20.0, 40.0, 60.0}) {
        if (units::nmToMetres(nm) < params_.maxRange_m) {
            c.ranges_m.push_back(units::nmToMetres(nm));
        }
    }
    c.ranges_m.push_back(params_.maxRange_m);
    return c;
}

bool Simulator::configure(const RadarSettings& settings) {
    const SensorCapabilities allowed = capabilities();
    const auto contains = [](const std::vector<double>& values, double v) {
        return std::find(values.begin(), values.end(), v) != values.end();
    };
    if (!contains(allowed.rotationPeriods_s, settings.rotationPeriod_s) ||
        !contains(allowed.ranges_m, settings.range_m)) {
        return false;
    }
    status_.settings = settings;
    applyStatus();
    return true;
}

bool Simulator::simulateFault(Subsystem unit, Health health) {
    status_.set(unit, health);
    applyStatus();
    return true;
}

void Simulator::applyStatus() {
    const RadarSettings& s = status_.settings;
    active_ = params_;
    active_.rotationPeriod_s = s.rotationPeriod_s;
    active_.maxRange_m = s.range_m;

    // More pulses on the target raise the SNR: a slower antenna looks longer,
    // and a shorter range allows a higher pulse rate.
    active_.referenceSnr_db += 10.0 * std::log10(s.rotationPeriod_s / params_.rotationPeriod_s) +
                               10.0 * std::log10(params_.maxRange_m / s.range_m);
    // Same false alarm density over a smaller area.
    calibratedReferenceSnr_db_ = active_.referenceSnr_db;
    const double rangeRatio = s.range_m / params_.maxRange_m;
    active_.falseAlarmsPerScan *= rangeRatio * rangeRatio;

    for (Subsystem unit : kSubsystems) {
        if (status_.of(unit) != Health::Degraded) {
            continue;
        }
        switch (unit) {
            case Subsystem::Antenna:
                active_.bearingSigma_deg *= kDegradedBearingNoiseFactor;
                break;
            case Subsystem::Transmitter:
            case Subsystem::Receiver:
                active_.referenceSnr_db -= kDegradedPowerLoss_db;
                break;
            case Subsystem::SignalProcessor:
                active_.falseAlarmsPerScan *= kDegradedFalseAlarmFactor;
                break;
        }
    }
}

void Simulator::spawn(const TargetSpec& spec) {
    targets_.push_back({nextTargetId_++, spec, toCartesian(spec.start), spec.heading_deg});
}

SweepData Simulator::advance(double dt_s) {
    SweepData out;
    out.startTime_s = time_s_;
    out.startBearing_deg = antennaBearing_deg_;
    out.sweep_deg = status_.antennaTurning() ? 360.0 * dt_s / active_.rotationPeriod_s : 0.0;

    time_s_ += dt_s;
    moveTargets(dt_s);
    removeDepartedTargets();
    maintainTraffic();

    out.endTime_s = time_s_;
    if (status_.detecting()) {
        detectTargets(out);
        addFalseAlarms(out);
    }

    antennaBearing_deg_ = normalizeBearing(antennaBearing_deg_ + out.sweep_deg);
    return out;
}

void Simulator::moveTargets(double dt_s) {
    for (auto& t : targets_) {
        const bool turning = time_s_ >= t.spec.turnStart_s && time_s_ < t.spec.turnEnd_s;
        if (turning) {
            t.heading_deg = normalizeBearing(t.heading_deg + t.spec.turnRate_dps * dt_s);
        }
        t.position += toCartesian({t.spec.speed_mps * dt_s, t.heading_deg});
    }
}

void Simulator::removeDepartedTargets() {
    const double limit = params_.maxRange_m * 1.05;
    targets_.erase(std::remove_if(targets_.begin(), targets_.end(),
                                  [limit](const Target& t) { return t.position.norm() > limit; }),
                   targets_.end());
}

void Simulator::maintainTraffic() {
    while (static_cast<int>(targets_.size()) < scenario_.minimumTraffic) {
        spawn(randomInboundTarget(rng_, params_.maxRange_m));
    }
}

Plot Simulator::makePlot(Polar truth, double snr_db) {
    std::normal_distribution<double> rangeNoise(0.0, active_.rangeSigma_m);
    std::normal_distribution<double> bearingNoise(0.0, active_.bearingSigma_deg);

    Plot plot;
    plot.time_s = time_s_;
    plot.polar = {std::max(0.0, truth.range_m + rangeNoise(rng_)),
                  normalizeBearing(truth.bearing_deg + bearingNoise(rng_))};
    plot.position = toCartesian(plot.polar);
    plot.snr_db = snr_db;
    return plot;
}

void Simulator::detectTargets(SweepData& out) {
    std::uniform_real_distribution<double> u(0.0, 1.0);

    for (const auto& t : targets_) {
        const Polar truth = toPolar(t.position);
        if (truth.range_m < active_.minRange_m || truth.range_m > active_.maxRange_m) {
            continue;
        }
        if (!bearingInSweep(truth.bearing_deg, out.startBearing_deg, out.sweep_deg)) {
            continue;
        }
        if (active_.earthCurvature &&
            truth.range_m > radarHorizon_m(active_.antennaHeight_m,
                                           t.spec.altitude_ft * units::kMetresPerFoot)) {
            continue;  // below the horizon: no primary echo and no IFF reply
        }
        if (u(rng_) >= probabilityOfDetection(t, truth)) {
            continue;  // missed this scan
        }

        const double snr = signalToNoise_db(active_, truth.range_m, t.spec.rcs_m2);
        Plot plot = makePlot(truth, snr);
        std::normal_distribution<double> fluctuation(0.0, t.spec.rcsFluctuation_db);
        plot.rcs_dbsm = rcsEstimate_dbsm(snr + fluctuation(fluctuationRng_), plot.polar.range_m);

        const bool hasTransponder = t.spec.squawk.has_value() || t.spec.mode5;
        if (hasTransponder && u(rng_) < active_.iffReplyProbability) {
            IffReply reply;
            reply.mode3a = t.spec.squawk;
            reply.altitude_ft = std::round(t.spec.altitude_ft / 100.0) * 100.0;
            reply.mode5Valid = t.spec.mode5;
            plot.iff = reply;
        }
        out.plots.push_back(plot);
    }
}

double Simulator::probabilityOfDetection(const Target& t, Polar truth) const {
    double pd = detectionProbability(active_, truth.range_m, t.spec.rcs_m2);
    const Vec2 velocity = toCartesian({t.spec.speed_mps, t.heading_deg});
    if (std::abs(radialSpeed(t.position, velocity)) < active_.mtiNotch_mps) {
        pd *= active_.mtiNotchPdFactor;
    }
    return pd;
}

void Simulator::addFalseAlarms(SweepData& out) {
    addRandomPlots(out, active_.falseAlarmsPerScan, active_.minRange_m, active_.maxRange_m);
    addRandomPlots(out, active_.groundClutterPerScan, active_.minRange_m,
                   active_.groundClutterRange_m);
}

void Simulator::addRandomPlots(SweepData& out, double perScan, double minRange_m,
                               double maxRange_m) {
    const double expected = perScan * out.sweep_deg / 360.0;
    if (expected <= 0.0 || maxRange_m <= minRange_m) {
        return;  // poisson_distribution requires mean > 0 (MSVC asserts on it)
    }
    std::poisson_distribution<int> count(expected);
    std::uniform_real_distribution<double> u(0.0, 1.0);

    const int n = count(rng_);
    const double rMin2 = minRange_m * minRange_m;
    const double rMax2 = maxRange_m * maxRange_m;
    for (int i = 0; i < n; ++i) {
        // sqrt of a uniform in r^2 gives a uniform density over area.
        const double r = std::sqrt(rMin2 + u(rng_) * (rMax2 - rMin2));
        const double b = normalizeBearing(out.startBearing_deg + u(rng_) * out.sweep_deg);
        Plot plot;
        plot.time_s = time_s_;
        plot.polar = {r, b};
        plot.position = toCartesian(plot.polar);
        plot.snr_db = active_.detectionThreshold_db + u(rng_) * 2.0;
        plot.rcs_dbsm = rcsEstimate_dbsm(plot.snr_db, r);
        out.plots.push_back(plot);
    }
}

double Simulator::rcsEstimate_dbsm(double measuredSnr_db, double range_m) const {
    // The radar equation solved for the RCS, with the radar's own calibration.
    const double r = std::max(range_m, 1.0);
    return measuredSnr_db - calibratedReferenceSnr_db_ + 40.0 * std::log10(r / params_.referenceRange_m);
}

std::vector<TruthTarget> Simulator::groundTruth() const {
    std::vector<TruthTarget> out;
    out.reserve(targets_.size());
    for (const auto& t : targets_) {
        out.push_back({t.id, t.position, toCartesian({t.spec.speed_mps, t.heading_deg}),
                       t.spec.altitude_ft, t.spec.kind});
    }
    return out;
}

}  // namespace radar
