#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "core/Geometry.h"

namespace radar {

// Standard identity, simplified from the NATO/STANAG categories.
// Friend/Neutral/Unknown are derived automatically from IFF; Hostile is
// only ever set by the operator (see Tracker::setManualIdentity).
enum class Identity : std::uint8_t { Unknown, Friend, Neutral, Hostile };

const char* toString(Identity id);

// Secondary-radar (IFF/SSR) reply correlated with a primary plot.
struct IffReply {
    std::optional<std::uint16_t> mode3a;  // 4-digit octal squawk, stored as its decimal digits e.g. 7700
    std::optional<double> altitude_ft;    // Mode C pressure altitude, 100 ft resolution
    bool mode5Valid{false};               // authenticated military (friendly) reply
};

// One primary-radar detection ("plot") after signal processing.
struct Plot {
    double time_s{0.0};
    Polar polar{};
    Vec2 position{};  // same measurement, Cartesian, for convenience
    double snr_db{0.0};
    std::optional<IffReply> iff;
};

// Everything the sensor produced while the antenna swept from
// startBearing_deg clockwise through sweep_deg, ending at endTime_s.
struct SweepData {
    double startTime_s{0.0};
    double endTime_s{0.0};
    double startBearing_deg{0.0};
    double sweep_deg{0.0};
    std::vector<Plot> plots;
};

// Ground truth, only available from a simulator. Used for the optional
// "truth" overlay and for tests; a real sensor returns nothing here.
struct TruthTarget {
    int id{0};
    Vec2 position{};
    Vec2 velocity{};
    double altitude_ft{0.0};
};

// Fixed properties of the sensor that the display needs to know.
struct SensorInfo {
    double maxRange_m{0.0};
    double rotationPeriod_s{0.0};
};

}  // namespace radar
