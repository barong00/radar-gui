#pragma once

#include <cstdint>
#include <random>
#include <vector>

#include "core/ISensorSource.h"
#include "core/Scenario.h"

namespace radar {

// Parameters of the simulated 2D primary surveillance radar with
// co-located secondary (IFF) interrogator.
struct RadarParams {
    double maxRange_m{150'000.0};
    double minRange_m{500.0};
    double rotationPeriod_s{4.0};      // 15 rpm, typical for an approach/air-defence radar

    double rangeSigma_m{50.0};         // 1-sigma measurement noise
    double bearingSigma_deg{0.15};

    // Simplified radar equation: SNR falls with R^4 and rises with RCS.
    // referenceSnr_db is the SNR of a 1 m^2 target at referenceRange_m.
    double referenceSnr_db{15.0};
    double referenceRange_m{100'000.0};
    // Probability of detection is a logistic function of SNR centred on
    // the detection threshold. Not Swerling-accurate, but monotonic and
    // easy to reason about.
    double detectionThreshold_db{13.0};
    double pdSlope_db{2.0};

    double falseAlarmsPerScan{8.0};    // clutter / noise plots per full rotation
    double iffReplyProbability{0.97};
};

// Probability of detection for a target of given RCS at given range.
double detectionProbability(const RadarParams& p, double range_m, double rcs_m2);
double signalToNoise_db(const RadarParams& p, double range_m, double rcs_m2);

// Deterministic (seeded) simulation of a rotating radar observing a
// scenario. Implements ISensorSource so it is interchangeable with a real
// data feed.
class Simulator final : public ISensorSource {
public:
    Simulator(RadarParams params, Scenario scenario, std::uint32_t seed);

    SweepData advance(double dt_s) override;
    double antennaBearing() const override { return antennaBearing_deg_; }
    double currentTime() const override { return time_s_; }
    SensorInfo info() const override { return {params_.maxRange_m, params_.rotationPeriod_s}; }
    std::vector<TruthTarget> groundTruth() const override;

    const RadarParams& params() const { return params_; }

private:
    struct Target {
        int id;
        TargetSpec spec;
        Vec2 position;
        double heading_deg;
    };

    void spawn(const TargetSpec& spec);
    void moveTargets(double dt_s);
    void removeDepartedTargets();
    void maintainTraffic();
    void detectTargets(SweepData& out);
    void addFalseAlarms(SweepData& out);
    Plot makePlot(Polar truth, double snr_db);

    RadarParams params_;
    Scenario scenario_;
    std::mt19937 rng_;
    std::vector<Target> targets_;
    double time_s_{0.0};
    double antennaBearing_deg_{0.0};
    int nextTargetId_{1};
};

}  // namespace radar
