#pragma once

#include <deque>
#include <iosfwd>
#include <memory>
#include <optional>
#include <string>

#include "core/ISensorSource.h"

namespace radar {

// The sensor's configuration and health from time_s on, until the next one.
struct SensorState {
    double time_s{0.0};
    double antennaBearing_deg{0.0};
    SensorStatus status;

    // The antenna turns at a constant rate, so its bearing needs no samples.
    double bearingAt(double time) const;
};

// What the sensor delivered, in time order. Tracks, alerts and events are not
// stored: replay computes them again from the same plots.
struct Recording {
    double start_s{0.0};
    double end_s{0.0};
    std::deque<SensorState> states;  // only the changes; the first one covers start_s
    std::deque<Plot> plots;

    bool empty() const { return states.empty(); }
};

// Records continuously and keeps the most recent part. Nobody knows in
// advance when something worth replaying will happen.
class Recorder {
public:
    static constexpr double kDefaultDuration_s = 4.0 * 3600.0;

    explicit Recorder(double maxDuration_s = kDefaultDuration_s) : maxDuration_s_(maxDuration_s) {}

    // `status` is the sensor's status during the sweep.
    void observe(const SweepData& sweep, const SensorStatus& status);
    const Recording& recording() const { return recording_; }

private:
    void discardOld();

    double maxDuration_s_;
    Recording recording_;
};

// Text format, one comma-separated record per line; see docs/DESIGN.md.
void writeRecording(std::ostream& out, const Recording& recording);

// Returns std::nullopt and sets `error` if the text is not a complete, valid
// recording. Files come from outside, so nothing in them is trusted.
std::optional<Recording> readRecording(std::istream& in, std::string& error);

// Plays a recording through the same interface as a live sensor.
class ReplaySource final : public ISensorSource {
public:
    // The recording must not be empty.
    explicit ReplaySource(std::shared_ptr<const Recording> recording);

    // Stops at the end of the recording.
    SweepData advance(double dt_s) override;
    double antennaBearing() const override;
    double currentTime() const override { return time_s_; }
    SensorStatus status() const override { return state().status; }
    std::optional<TimeSpan> recordedSpan() const override {
        return TimeSpan{recording_->start_s, recording_->end_s};
    }

private:
    const SensorState& state() const { return recording_->states[state_]; }

    std::shared_ptr<const Recording> recording_;
    double time_s_;
    std::size_t state_{0};
    std::size_t nextPlot_{0};
};

}  // namespace radar
