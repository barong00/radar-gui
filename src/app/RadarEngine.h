#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include <deque>
#include <functional>
#include <memory>

#include "core/AlertMonitor.h"
#include "core/ISensorSource.h"
#include "core/Tracker.h"


// Owns the data pipeline (sensor -> tracker -> alerts) and drives it in time.
//
// Runs on the GUI thread: one simulated step costs microseconds, so a
// worker thread would add locking for no measurable benefit (see
// docs/DESIGN.md, "Threading"). The engine never paints; views read its
// state when `updated()` fires, and every change requested by the operator
// comes in through the slots below - the single place where state mutates.
class RadarEngine : public QObject {
    Q_OBJECT

public:
    using SensorFactory = std::function<std::unique_ptr<radar::ISensorSource>()>;

    explicit RadarEngine(SensorFactory factory, QObject* parent = nullptr);

    // Discard all state and start again from a fresh sensor.
    void restart(SensorFactory factory);

    bool isPaused() const { return paused_; }
    double timeScale() const { return timeScale_; }

    // Run the pipeline for `seconds` of simulated time as fast as possible.
    void fastForward(double seconds);

    // Stop following the wall clock; time then only moves via fastForward().
    // Used for deterministic headless rendering.
    void detachFromWallClock() { timer_.stop(); }

    const radar::ISensorSource& sensor() const { return *sensor_; }
    const radar::Tracker& tracker() const { return tracker_; }
    const radar::AlertMonitor& alerts() const { return alerts_; }
    const std::deque<radar::Plot>& recentPlots() const { return recentPlots_; }
    double now() const { return sensor_->currentTime(); }

    // Number of antenna rotations a raw plot stays visible ("afterglow").
    static constexpr double kPlotPersistenceScans = 1.0;

public slots:
    void setPaused(bool paused);
    void setTimeScale(double scale) { timeScale_ = scale; }
    void setManualIdentity(int trackNumber, radar::Identity identity);
    void clearManualIdentity(int trackNumber);
    void acknowledgeAlert(int trackNumber);
    void acknowledgeAllAlerts();
    void setAlertRange(double metres);

signals:
    void updated();

private slots:
    void onTimer();

private:
    void step(double dt_s);
    void advanceBy(double seconds);
    void prunePlots();

    static constexpr double kMaxStep_s = 0.05;  // antenna moves 4.5 deg per step at 15 rpm

    std::unique_ptr<radar::ISensorSource> sensor_;
    radar::Tracker tracker_;
    radar::AlertMonitor alerts_;
    std::deque<radar::Plot> recentPlots_;

    QTimer timer_;
    QElapsedTimer wallClock_;
    double timeScale_{1.0};
    bool paused_{false};
};
