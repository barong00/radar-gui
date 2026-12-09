#pragma once

#include <vector>

#include "core/Types.h"

namespace radar {

// The seam between "where the data comes from" and everything else.
//
// The GUI and tracker only ever talk to this interface. Today the single
// implementation is the built-in Simulator; a network receiver (for example
// ASTERIX CAT-048 over UDP) or a recording player would implement the same
// contract. Time is pushed in by the caller so the same code runs in real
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
    virtual SensorInfo info() const = 0;

    // Optional: only simulators can answer this.
    virtual std::vector<TruthTarget> groundTruth() const { return {}; }
};

}  // namespace radar
