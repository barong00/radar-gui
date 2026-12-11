#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>

#include "core/AlertMonitor.h"
#include "core/EventLog.h"
#include "core/ISensorSource.h"
#include "core/Recording.h"
#include "core/SystemMonitor.h"
#include "core/TrackClassifier.h"
#include "core/TrackFeatures.h"
#include "core/Tracker.h"

class ClassificationService;


// Owns the data pipeline (sensor -> tracker -> alerts -> log) and drives it in time.
//
// Runs on the GUI thread: one simulated step costs microseconds, so a
// worker thread would add locking for no measurable benefit (see
// docs/DESIGN.md, "Threading"). The engine never paints; views read its
// state when `updated()` fires, and every change requested by the operator
// comes in through the slots below - the single place where state mutates.
//
// There are two pipelines: the live one, which is always recorded, and an
// optional replay of a recording. While a replay is shown, the live picture
// waits where it was.
class RadarEngine : public QObject {
    Q_OBJECT

public:
    using SensorFactory = std::function<std::unique_ptr<radar::ISensorSource>()>;

    explicit RadarEngine(SensorFactory factory, QObject* parent = nullptr);
    ~RadarEngine() override;

    // Discard all state and start the live picture again from a fresh sensor.
    void restart(SensorFactory factory);

    bool isPaused() const { return paused_; }
    double timeScale() const { return timeScale_; }

    // Run the pipeline for `seconds` of simulated time as fast as possible.
    void fastForward(double seconds);

    // Stop following the wall clock; time then only moves via fastForward().
    // Used for deterministic headless rendering.
    void detachFromWallClock() { timer_.stop(); }

    const radar::ISensorSource& sensor() const { return *active().sensor; }
    const radar::Tracker& tracker() const { return active().tracker; }
    const radar::AlertMonitor& alerts() const { return active().alerts; }
    const radar::SystemMonitor& systemAlarms() const { return active().system; }
    const radar::EventLog& log() const { return active().log; }
    const std::deque<radar::Plot>& recentPlots() const { return active().recentPlots; }
    double now() const { return sensor().currentTime(); }

    // What the live sensor delivered recently, ready to save or replay.
    const radar::Recording& liveRecording() const { return recorder_.recording(); }

    // Target classification. Optional: without a model the radar works as before.
    // Returns an error message, or an empty string if the model was loaded.
    QString loadClassifier(const QString& path);
    bool classifierAvailable() const { return classifier_ != nullptr; }
    QString classifierStatus() const { return classifierStatus_; }
    double classifierThreshold() const;
    // Empty while a track has too few updates, or without a model.
    std::optional<radar::Classification> classification(int trackNumber) const;
    std::optional<radar::FeatureVector> features(int trackNumber) const;
    // Blocks until all classification results are in. For tests and screenshots.
    void waitForClassifier();

    bool isReplay() const { return replay_ != nullptr; }
    bool replayFinished() const;

    // Number of antenna rotations a raw plot stays visible ("afterglow").
    static constexpr double kPlotPersistenceScans = 1.0;

public slots:
    void setPaused(bool paused);
    void setTimeScale(double scale) { timeScale_ = scale; }
    void setManualIdentity(int trackNumber, radar::Identity identity);
    void clearManualIdentity(int trackNumber);
    void acknowledgeAlert(int trackNumber);
    void acknowledgeAllAlerts();  // track alerts and radar alarms
    void acknowledgeSystemAlarms();
    void setAlertRange(double metres);

    // Live radar only. Returns false if the sensor refused.
    bool configureRadar(const radar::RadarSettings& settings);
    bool simulateFault(radar::Subsystem unit, radar::Health health);

    // Show a recording from its start. Must not be empty.
    void startReplay(std::shared_ptr<const radar::Recording> recording);
    // Jump to a time in the replay. Going back computes the picture again from the start.
    void seekReplay(double time_s);
    void stopReplay();

signals:
    void updated();
    // The tracks and the log were replaced, not continued: restart, replay or seek.
    void sessionChanged();

private slots:
    void onTimer();

private:
    struct Pipeline {
        Pipeline(std::unique_ptr<radar::ISensorSource> source, double alertRange_m);
        std::unique_ptr<radar::ISensorSource> sensor;
        radar::Tracker tracker;
        radar::AlertMonitor alerts;
        radar::SystemMonitor system;
        radar::EventLog log;
        std::deque<radar::Plot> recentPlots;
        radar::FeatureExtractor features;
        std::map<int, radar::Classification> classes;  // by Track::internalId
        std::uint64_t id;
    };

    Pipeline& active() { return replay_ ? *replay_ : *live_; }
    const Pipeline& active() const { return replay_ ? *replay_ : *live_; }
    void step(double dt_s);
    void advanceBy(double seconds);
    void evaluateAlerts();
    void prunePlots();
    void classify(Pipeline& p);
    void onClassified(std::uint64_t pipeline, double time_s, const std::vector<std::pair<int, radar::Classification>>& results);
    const radar::Track* findTrack(int trackNumber) const;
    std::unique_ptr<Pipeline> newPipeline(std::unique_ptr<radar::ISensorSource> source);
    void endPipeline(std::unique_ptr<Pipeline>& p);

    static constexpr double kMaxStep_s = 0.05;  // antenna moves 4.5 deg per step at 15 rpm

    std::unique_ptr<Pipeline> live_;
    std::unique_ptr<Pipeline> replay_;
    std::shared_ptr<const radar::Recording> replayRecording_;
    radar::Recorder recorder_;
    double alertRange_m_;
    std::uint64_t nextPipelineId_{1};
    ClassificationService* classifier_{nullptr};
    QString classifierStatus_{"no model loaded"};

    QTimer timer_;
    QElapsedTimer wallClock_;
    double timeScale_{1.0};
    bool paused_{false};
};
