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

    double falseAlarmsPerScan{8.0};    // thermal-noise plots per rotation, anywhere in coverage
    double iffReplyProbability{0.97};

    // Line of sight. Radar waves travel in (nearly) straight lines, so the
    // earth's curvature hides low targets beyond the radar horizon.
    double antennaHeight_m{15.0};
    bool earthCurvature{true};

    // MTI (moving target indication) removes echoes with ~zero Doppler to
    // suppress ground clutter. Side effect: a target flying tangentially
    // (radial speed near zero) is suppressed too - the "blind speed" notch.
    double mtiNotch_mps{8.0};          // |radial speed| below this is attenuated
    double mtiNotchPdFactor{0.1};      // Pd multiplier inside the notch

    // Ground clutter that leaks through MTI, concentrated near the radar.
    double groundClutterPerScan{3.0};
    double groundClutterRange_m{8'000.0};
};

// Effect of a degraded subsystem. A failed one stops all detection.
inline constexpr double kDegradedPowerLoss_db = 6.0;         // transmitter or receiver
inline constexpr double kDegradedBearingNoiseFactor = 3.0;   // antenna
inline constexpr double kDegradedFalseAlarmFactor = 4.0;     // signal processor

// Maximum line-of-sight range for a target at the given height, using the
// standard 4/3-earth-radius model for atmospheric refraction:
//   d[km] = 4.12 * (sqrt(h_antenna[m]) + sqrt(h_target[m]))
double radarHorizon_m(double antennaHeight_m, double targetHeight_m);

// Component of the target velocity along the line of sight (positive = receding).
double radialSpeed(Vec2 position, Vec2 velocity);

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
    SensorStatus status() const override { return status_; }
    SensorCapabilities capabilities() const override;
    bool configure(const RadarSettings& settings) override;
    std::vector<TruthTarget> groundTruth() const override;
    bool simulateFault(Subsystem unit, Health health) override;

    const RadarParams& params() const { return params_; }

private:
    struct Target {
        int id;
        TargetSpec spec;
        Vec2 position;
        double heading_deg;
    };

    void applyStatus();
    void spawn(const TargetSpec& spec);
    void moveTargets(double dt_s);
    void removeDepartedTargets();
    void maintainTraffic();
    void detectTargets(SweepData& out);
    void addFalseAlarms(SweepData& out);
    void addRandomPlots(SweepData& out, double perScan, double minRange_m, double maxRange_m);
    double probabilityOfDetection(const Target& t, Polar truth) const;
    Plot makePlot(Polar truth, double snr_db);
    double rcsEstimate_dbsm(double measuredSnr_db, double range_m) const;

    RadarParams params_;  // as built; its range also bounds the simulated traffic
    SensorStatus status_;
    RadarParams active_;  // params_ with the operator's settings and faults applied
    // The SNR of 1 m^2 at the reference range that the radar believes it has:
    // it knows its own settings, but not a fault that costs it power.
    double calibratedReferenceSnr_db_;
    Scenario scenario_;
    std::mt19937 rng_;
    std::mt19937 fluctuationRng_;  // separate, so detection draws stay as they were
    std::vector<Target> targets_;
    double time_s_{0.0};
    double antennaBearing_deg_{0.0};
    int nextTargetId_{1};
};

}  // namespace radar
