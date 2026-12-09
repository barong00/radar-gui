#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include <deque>
#include <functional>
#include <memory>

#include "core/ISensorSource.h"
#include "core/Tracker.h"

// Owns the data pipeline (sensor -> tracker) and drives it in time.
//
// Runs on the GUI thread: one simulated step costs microseconds, so a
// worker thread would add locking for no measurable benefit (see
// docs/DESIGN.md, "Threading"). The engine never paints; views read its
// state when `updated()` fires.
class RadarEngine : public QObject {
    Q_OBJECT

public:
    using SensorFactory = std::function<std::unique_ptr<radar::ISensorSource>()>;

    explicit RadarEngine(SensorFactory factory, QObject* parent = nullptr);

    // Discard all state and start again from a fresh sensor.
    void restart(SensorFactory factory);

    void setPaused(bool paused);
    bool isPaused() const { return paused_; }
    void setTimeScale(double scale) { timeScale_ = scale; }
    double timeScale() const { return timeScale_; }

    // Stop following the wall clock; time then only moves via fastForward().
    // Used for deterministic headless rendering.
    void detachFromWallClock() { timer_.stop(); }

    // Run the pipeline for `seconds` of simulated time as fast as possible.
    void fastForward(double seconds);

    const radar::ISensorSource& sensor() const { return *sensor_; }
    const radar::Tracker& tracker() const { return tracker_; }
    const std::deque<radar::Plot>& recentPlots() const { return recentPlots_; }

    // Number of antenna rotations a raw plot stays visible ("afterglow").
    static constexpr double kPlotPersistenceScans = 1.0;

public slots:
    void setManualIdentity(int trackNumber, int identityOrAuto);  // -1 = automatic

signals:
    void updated();

private slots:
    void onTimer();

private:
    void step(double dt_s);
    void prunePlots();

    static constexpr double kMaxStep_s = 0.05;  // antenna moves 4.5 deg per step at 15 rpm

    std::unique_ptr<radar::ISensorSource> sensor_;
    radar::Tracker tracker_;
    std::deque<radar::Plot> recentPlots_;

    QTimer timer_;
    QElapsedTimer wallClock_;
    double timeScale_{1.0};
    bool paused_{false};
};
