#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <random>
#include <vector>

#include "core/Geometry.h"
#include "core/Types.h"

namespace radar {

// Initial state and behaviour of one simulated aircraft.
struct TargetSpec {
    TargetKind kind{TargetKind::Airliner};
    Polar start{};               // initial position relative to the radar
    double heading_deg{0.0};     // initial course
    double speed_mps{0.0};
    double altitude_ft{0.0};
    double rcs_m2{1.0};          // radar cross section, drives detection probability
    // Scan-to-scan fluctuation of the measured RCS (1 sigma). Rotor blades
    // make a helicopter's echo fluctuate more than a jet's.
    double rcsFluctuation_db{2.0};

    // Constant-rate turn applied while turnStart_s <= t < turnEnd_s.
    // A non-zero rate with the default window models a continuous orbit.
    double turnRate_dps{0.0};    // positive = turning right (clockwise)
    double turnStart_s{0.0};
    double turnEnd_s{std::numeric_limits<double>::infinity()};

    // Transponder fit. No squawk and no Mode 5 means a silent target.
    std::optional<std::uint16_t> squawk;
    bool mode5{false};
};

struct Scenario {
    std::vector<TargetSpec> targets;
    // The simulator spawns random inbound civil traffic so that at least
    // this many targets are always airborne within coverage.
    int minimumTraffic{10};
};

// Hand-built scenario that exercises every feature of the display:
// civil traffic, friendly military, a manoeuvring fighter, a silent fast
// inbound, a hard-to-detect drone, and a 7700 emergency.
Scenario defaultScenario();

// A plausible random civil aircraft entering coverage near the edge and
// heading roughly towards the radar. About 1 in 10 has no transponder.
TargetSpec randomInboundTarget(std::mt19937& rng, double maxRange_m);

}  // namespace radar
