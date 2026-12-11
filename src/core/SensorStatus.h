#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace radar {

enum class RadarMode : std::uint8_t {
    Standby,  // antenna turns, transmitter off: no detections
    Operate,
};

// What the operator may change while the radar runs.
struct RadarSettings {
    RadarMode mode{RadarMode::Operate};
    double rotationPeriod_s{4.0};
    double range_m{150'000.0};  // instrumented range

    bool operator==(const RadarSettings& o) const {
        return mode == o.mode && rotationPeriod_s == o.rotationPeriod_s && range_m == o.range_m;
    }
    bool operator!=(const RadarSettings& o) const { return !(*this == o); }
};

// The values a sensor accepts. Empty lists: it cannot be configured.
struct SensorCapabilities {
    std::vector<double> rotationPeriods_s;
    std::vector<double> ranges_m;

    bool configurable() const { return !rotationPeriods_s.empty() && !ranges_m.empty(); }
};

enum class Subsystem : std::uint8_t { Antenna, Transmitter, Receiver, SignalProcessor };
inline constexpr std::array<Subsystem, 4> kSubsystems{
    Subsystem::Antenna, Subsystem::Transmitter, Subsystem::Receiver, Subsystem::SignalProcessor};

enum class Health : std::uint8_t { Ok, Degraded, Failed };

const char* toString(RadarMode mode);
const char* toString(Subsystem unit);
const char* toString(Health health);

struct SensorStatus {
    RadarSettings settings;
    std::array<Health, kSubsystems.size()> health{};  // all Ok

    Health of(Subsystem unit) const { return health[static_cast<std::size_t>(unit)]; }
    void set(Subsystem unit, Health h) { health[static_cast<std::size_t>(unit)] = h; }

    bool antennaTurning() const { return of(Subsystem::Antenna) != Health::Failed; }
    // True if the radar can detect anything at all.
    bool detecting() const;

    bool operator==(const SensorStatus& o) const {
        return settings == o.settings && health == o.health;
    }
    bool operator!=(const SensorStatus& o) const { return !(*this == o); }
};

}  // namespace radar
