#include "app/RadarEngine.h"

#include <algorithm>

namespace {

radar::TrackerParams trackerParamsFor(const radar::ISensorSource& sensor) {
    radar::TrackerParams p;
    p.scanPeriod_s = sensor.info().rotationPeriod_s;
    return p;
}

}  // namespace

RadarEngine::RadarEngine(SensorFactory factory, QObject* parent)
    : QObject(parent), sensor_(factory()), tracker_(trackerParamsFor(*sensor_)) {
    timer_.setTimerType(Qt::PreciseTimer);
    timer_.setInterval(16);  // ~60 Hz repaint; sim steps are decoupled from this
    connect(&timer_, &QTimer::timeout, this, &RadarEngine::onTimer);
    wallClock_.start();
    timer_.start();
}

void RadarEngine::restart(SensorFactory factory) {
    sensor_ = factory();
    tracker_ = radar::Tracker(trackerParamsFor(*sensor_));
    recentPlots_.clear();
    wallClock_.restart();
    emit updated();
}

void RadarEngine::setPaused(bool paused) {
    paused_ = paused;
    wallClock_.restart();  // don't "catch up" the paused interval on resume
}

void RadarEngine::setManualIdentity(int trackNumber, int identityOrAuto) {
    std::optional<radar::Identity> id;
    if (identityOrAuto >= 0) {
        id = static_cast<radar::Identity>(identityOrAuto);
    }
    tracker_.setManualIdentity(trackNumber, id);
    emit updated();
}

void RadarEngine::fastForward(double seconds) {
    double remaining = seconds;
    while (remaining > 1e-9) {
        const double dt = std::min(kMaxStep_s, remaining);
        step(dt);
        remaining -= dt;
    }
    emit updated();
}

void RadarEngine::onTimer() {
    const double wall = static_cast<double>(wallClock_.restart()) / 1000.0;
    if (paused_) {
        return;
    }
    // Clamp so a stalled event loop (debugger, window drag) does not
    // trigger a huge burst of catch-up work.
    double remaining = std::min(wall, 0.25) * timeScale_;
    while (remaining > 1e-9) {
        const double dt = std::min(kMaxStep_s, remaining);
        step(dt);
        remaining -= dt;
    }
    emit updated();
}

void RadarEngine::step(double dt_s) {
    const radar::SweepData sweep = sensor_->advance(dt_s);
    tracker_.process(sweep);
    recentPlots_.insert(recentPlots_.end(), sweep.plots.begin(), sweep.plots.end());
    prunePlots();
}

void RadarEngine::prunePlots() {
    const double cutoff =
        sensor_->currentTime() - kPlotPersistenceScans * sensor_->info().rotationPeriod_s;
    while (!recentPlots_.empty() && recentPlots_.front().time_s < cutoff) {
        recentPlots_.pop_front();
    }
}
