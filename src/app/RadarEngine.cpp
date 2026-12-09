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
    alerts_.clear();
    recentPlots_.clear();
    wallClock_.restart();
    emit updated();
}

void RadarEngine::setPaused(bool paused) {
    paused_ = paused;
    wallClock_.restart();  // don't "catch up" the paused interval on resume
    emit updated();
}

void RadarEngine::setManualIdentity(int trackNumber, radar::Identity identity) {
    tracker_.setManualIdentity(trackNumber, identity);
    alerts_.update(tracker_.tracks(), now());  // identity changes zone alerts
    emit updated();
}

void RadarEngine::clearManualIdentity(int trackNumber) {
    tracker_.setManualIdentity(trackNumber, std::nullopt);
    alerts_.update(tracker_.tracks(), now());
    emit updated();
}

void RadarEngine::acknowledgeAlert(int trackNumber) {
    alerts_.acknowledge(trackNumber);
    emit updated();
}

void RadarEngine::acknowledgeAllAlerts() {
    alerts_.acknowledgeAll();
    emit updated();
}

void RadarEngine::setAlertRange(double metres) {
    alerts_.setZoneRange(metres);
    alerts_.update(tracker_.tracks(), now());
    emit updated();
}

void RadarEngine::fastForward(double seconds) {
    advanceBy(seconds);
    emit updated();
}

void RadarEngine::onTimer() {
    const double wall = static_cast<double>(wallClock_.restart()) / 1000.0;
    if (paused_) {
        return;
    }
    // Clamp so a stalled event loop (debugger, window drag) does not
    // trigger a huge burst of catch-up work.
    advanceBy(std::min(wall, 0.25) * timeScale_);
    emit updated();
}

void RadarEngine::advanceBy(double seconds) {
    double remaining = seconds;
    while (remaining > 1e-9) {
        const double dt = std::min(kMaxStep_s, remaining);
        step(dt);
        remaining -= dt;
    }
    alerts_.update(tracker_.tracks(), now());
}

void RadarEngine::step(double dt_s) {
    const radar::SweepData sweep = sensor_->advance(dt_s);
    tracker_.process(sweep);
    recentPlots_.insert(recentPlots_.end(), sweep.plots.begin(), sweep.plots.end());
    prunePlots();
}

void RadarEngine::prunePlots() {
    const double cutoff = now() - kPlotPersistenceScans * sensor_->info().rotationPeriod_s;
    while (!recentPlots_.empty() && recentPlots_.front().time_s < cutoff) {
        recentPlots_.pop_front();
    }
}
