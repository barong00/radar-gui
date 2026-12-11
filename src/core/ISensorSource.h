#pragma once

#include <optional>
#include <vector>

#include "core/SensorStatus.h"
#include "core/Types.h"

namespace radar {

// The seam between "where the data comes from" and everything else.
//
// The GUI and tracker only ever talk to this interface. It is implemented by
// the built-in Simulator and by ReplaySource, which plays a recording; a
// network receiver (for example ASTERIX CAT-048 over UDP) would implement the
// same contract. Time is pushed in by the caller so the same code runs in real
// time, faster than real time, or stepped deterministically in tests.
class ISensorSource {
public:
    virtual ~ISensorSource() = default;

    ISensorSource() = default;
    ISensorSource(const ISensorSource&) = delete;
    ISensorSource& operator=(const ISensorSource&) = delete;
    ISensorSource(ISensorSource&&) = delete;
    ISensorSource& operator=(ISensorSource&&) = delete;

    // Advance the sensor by dt seconds and return what was detected in the
    // sector the antenna swept during that interval.
    virtual SweepData advance(double dt_s) = 0;

    virtual double antennaBearing() const = 0;
    virtual double currentTime() const = 0;
    virtual SensorStatus status() const = 0;

    // Optional: change the radar's settings to values listed in
    // capabilities(). Returns false, and changes nothing, for any other value.
    virtual SensorCapabilities capabilities() const { return {}; }
    virtual bool configure(const RadarSettings& /*settings*/) { return false; }

    // Optional: only a recording has a fixed beginning and end.
    virtual std::optional<TimeSpan> recordedSpan() const { return std::nullopt; }

    // Optional: only simulators can do this.
    virtual std::vector<TruthTarget> groundTruth() const { return {}; }
    virtual bool simulateFault(Subsystem /*unit*/, Health /*health*/) { return false; }
};

}  // namespace radar
