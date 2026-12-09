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
    : params_(params), scenario_(std::move(scenario)), rng_(seed) {
    for (const auto& spec : scenario_.targets) {
        spawn(spec);
    }
    maintainTraffic();
}

void Simulator::spawn(const TargetSpec& spec) {
    targets_.push_back({nextTargetId_++, spec, toCartesian(spec.start), spec.heading_deg});
}

SweepData Simulator::advance(double dt_s) {
    SweepData out;
    out.startTime_s = time_s_;
    out.startBearing_deg = antennaBearing_deg_;
    out.sweep_deg = 360.0 * dt_s / params_.rotationPeriod_s;

    time_s_ += dt_s;
    moveTargets(dt_s);
    removeDepartedTargets();
    maintainTraffic();

    out.endTime_s = time_s_;
    detectTargets(out);
    addFalseAlarms(out);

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
    std::normal_distribution<double> rangeNoise(0.0, params_.rangeSigma_m);
    std::normal_distribution<double> bearingNoise(0.0, params_.bearingSigma_deg);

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
        if (truth.range_m < params_.minRange_m || truth.range_m > params_.maxRange_m) {
            continue;
        }
        if (!bearingInSweep(truth.bearing_deg, out.startBearing_deg, out.sweep_deg)) {
            continue;
        }
        if (params_.earthCurvature &&
            truth.range_m > radarHorizon_m(params_.antennaHeight_m,
                                           t.spec.altitude_ft * units::kMetresPerFoot)) {
            continue;  // below the horizon: no primary echo and no IFF reply
        }
        if (u(rng_) >= probabilityOfDetection(t, truth)) {
            continue;  // missed this scan
        }

        Plot plot = makePlot(truth, signalToNoise_db(params_, truth.range_m, t.spec.rcs_m2));

        const bool hasTransponder = t.spec.squawk.has_value() || t.spec.mode5;
        if (hasTransponder && u(rng_) < params_.iffReplyProbability) {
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
    double pd = detectionProbability(params_, truth.range_m, t.spec.rcs_m2);
    const Vec2 velocity = toCartesian({t.spec.speed_mps, t.heading_deg});
    if (std::abs(radialSpeed(t.position, velocity)) < params_.mtiNotch_mps) {
        pd *= params_.mtiNotchPdFactor;
    }
    return pd;
}

void Simulator::addFalseAlarms(SweepData& out) {
    addRandomPlots(out, params_.falseAlarmsPerScan, params_.minRange_m, params_.maxRange_m);
    addRandomPlots(out, params_.groundClutterPerScan, params_.minRange_m,
                   params_.groundClutterRange_m);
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
        plot.snr_db = params_.detectionThreshold_db + u(rng_) * 2.0;
        out.plots.push_back(plot);
    }
}

std::vector<TruthTarget> Simulator::groundTruth() const {
    std::vector<TruthTarget> out;
    out.reserve(targets_.size());
    for (const auto& t : targets_) {
        out.push_back({t.id, t.position, toCartesian({t.spec.speed_mps, t.heading_deg}),
                       t.spec.altitude_ft});
    }
    return out;
}

}  // namespace radar
