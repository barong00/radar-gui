#include "app/RadarEngine.h"

#include <algorithm>
#include <cmath>

#include "app/ClassificationService.h"

namespace {

radar::TrackerParams trackerParamsFor(const radar::ISensorSource& sensor) {
    radar::TrackerParams p;
    p.scanPeriod_s = sensor.status().settings.rotationPeriod_s;
    return p;
}

}  // namespace

RadarEngine::Pipeline::Pipeline(std::unique_ptr<radar::ISensorSource> source, double alertRange_m)
    : sensor(std::move(source)), tracker(trackerParamsFor(*sensor)), alerts(alertRange_m) {
    system.update(sensor->status(), sensor->currentTime());
    log.observeSystem(sensor->status().settings, system.alarms(), sensor->currentTime());
}

RadarEngine::RadarEngine(SensorFactory factory, QObject* parent)
    : QObject(parent), alertRange_m_(radar::AlertMonitor().zoneRange()) {
    live_ = newPipeline(factory());
    timer_.setTimerType(Qt::PreciseTimer);
    timer_.setInterval(16);  // ~60 Hz repaint; sim steps are decoupled from this
    connect(&timer_, &QTimer::timeout, this, &RadarEngine::onTimer);
    wallClock_.start();
    timer_.start();
}

RadarEngine::~RadarEngine() {
    delete classifier_;  // stops its thread before the pipelines go
}

std::unique_ptr<RadarEngine::Pipeline> RadarEngine::newPipeline(
    std::unique_ptr<radar::ISensorSource> source) {
    auto p = std::make_unique<Pipeline>(std::move(source), alertRange_m_);
    p->id = nextPipelineId_++;
    return p;
}

void RadarEngine::endPipeline(std::unique_ptr<Pipeline>& p) {
    if (p != nullptr && classifier_ != nullptr) {
        classifier_->endSession(p->id);
    }
    p.reset();
}

QString RadarEngine::loadClassifier(const QString& path) {
    ClassificationService::LoadResult loaded = ClassificationService::load(path);
    if (!loaded.model) {
        classifierStatus_ = "off: " + loaded.error;
        return loaded.error;
    }
    delete classifier_;
    classifier_ = new ClassificationService(
        loaded.model,
        [this](std::uint64_t pipeline, double time_s, const auto& results) {
            onClassified(pipeline, time_s, results);
        },
        this);
    classifierStatus_ = QString("random forest, %1 trees, Unknown below %2 %")
                            .arg(loaded.model->treeCount())
                            .arg(std::lround(loaded.model->unknownThreshold() * 100.0));
    return {};
}

double RadarEngine::classifierThreshold() const {
    return classifier_ != nullptr ? classifier_->model().unknownThreshold() : 0.0;
}

const radar::Track* RadarEngine::findTrack(int trackNumber) const {
    return trackNumber == 0 ? nullptr : active().tracker.findByTrackNumber(trackNumber);
}

std::optional<radar::Classification> RadarEngine::classification(int trackNumber) const {
    const radar::Track* t = findTrack(trackNumber);
    if (t == nullptr) {
        return std::nullopt;
    }
    const auto it = active().classes.find(t->internalId);
    return it == active().classes.end() ? std::nullopt
                                        : std::optional<radar::Classification>(it->second);
}

std::optional<radar::FeatureVector> RadarEngine::features(int trackNumber) const {
    const radar::Track* t = findTrack(trackNumber);
    return t == nullptr ? std::nullopt : active().features.features(t->internalId);
}

void RadarEngine::waitForClassifier() {
    if (classifier_ != nullptr) {
        classifier_->waitUntilIdle();
    }
}

void RadarEngine::classify(Pipeline& p) {
    const radar::FeatureExtractor::Changes changes = p.features.observe(p.tracker.tracks());
    for (int id : changes.removed) {
        p.classes.erase(id);
    }
    if (classifier_ == nullptr || (changes.updated.empty() && changes.removed.empty())) {
        return;
    }
    std::vector<ClassificationService::Request> requests;
    for (int id : changes.updated) {
        requests.push_back({id, *p.features.features(id)});
    }
    classifier_->submit(p.id, p.sensor->currentTime(), std::move(requests), changes.removed);
}

void RadarEngine::onClassified(std::uint64_t pipeline, double time_s,
                               const std::vector<std::pair<int, radar::Classification>>& results) {
    Pipeline* p = nullptr;
    for (Pipeline* candidate : {live_.get(), replay_.get()}) {
        if (candidate != nullptr && candidate->id == pipeline) {
            p = candidate;
        }
    }
    if (p == nullptr) {
        return;  // from a pipeline that no longer exists
    }
    for (const auto& [id, result] : results) {
        const auto track = std::find_if(p->tracker.tracks().begin(), p->tracker.tracks().end(),
                                        [id = id](const radar::Track& t) { return t.internalId == id; });
        if (track == p->tracker.tracks().end() || !track->isDisplayed()) {
            continue;  // dropped meanwhile
        }
        const auto old = p->classes.find(id);
        const radar::TargetClass before =
            old == p->classes.end() ? radar::TargetClass::Unknown : old->second.targetClass;
        p->classes[id] = result;
        if (result.targetClass != before) {
            p->log.observeClassification(*track, result.targetClass, result.confidence, time_s);
        }
    }
    emit updated();
}

void RadarEngine::restart(SensorFactory factory) {
    endPipeline(replay_);
    replayRecording_.reset();
    endPipeline(live_);
    live_ = newPipeline(factory());
    recorder_ = radar::Recorder();
    wallClock_.restart();
    emit sessionChanged();
    emit updated();
}

void RadarEngine::setPaused(bool paused) {
    paused_ = paused;
    wallClock_.restart();  // don't "catch up" the paused interval on resume
    emit updated();
}

void RadarEngine::setManualIdentity(int trackNumber, radar::Identity identity) {
    active().tracker.setManualIdentity(trackNumber, identity);
    evaluateAlerts();  // identity changes zone alerts
    emit updated();
}

void RadarEngine::clearManualIdentity(int trackNumber) {
    active().tracker.setManualIdentity(trackNumber, std::nullopt);
    evaluateAlerts();
    emit updated();
}

void RadarEngine::acknowledgeAlert(int trackNumber) {
    active().alerts.acknowledge(trackNumber);
    evaluateAlerts();
    emit updated();
}

void RadarEngine::acknowledgeAllAlerts() {
    active().alerts.acknowledgeAll();
    active().system.acknowledgeAll();
    evaluateAlerts();
    emit updated();
}

void RadarEngine::acknowledgeSystemAlarms() {
    active().system.acknowledgeAll();
    evaluateAlerts();
    emit updated();
}

void RadarEngine::setAlertRange(double metres) {
    alertRange_m_ = metres;
    for (Pipeline* p : {live_.get(), replay_.get()}) {
        if (p != nullptr) {
            p->alerts.setZoneRange(metres);
        }
    }
    evaluateAlerts();
    emit updated();
}

bool RadarEngine::configureRadar(const radar::RadarSettings& settings) {
    if (isReplay() || !live_->sensor->configure(settings)) {
        return false;
    }
    evaluateAlerts();
    emit updated();
    return true;
}

bool RadarEngine::simulateFault(radar::Subsystem unit, radar::Health health) {
    if (isReplay() || !live_->sensor->simulateFault(unit, health)) {
        return false;
    }
    evaluateAlerts();
    emit updated();
    return true;
}

void RadarEngine::startReplay(std::shared_ptr<const radar::Recording> recording) {
    replayRecording_ = std::move(recording);
    endPipeline(replay_);
    replay_ = newPipeline(std::make_unique<radar::ReplaySource>(replayRecording_));
    wallClock_.restart();
    emit sessionChanged();
    emit updated();
}

void RadarEngine::seekReplay(double time_s) {
    if (!isReplay()) {
        return;
    }
    const double target = std::clamp(time_s, replayRecording_->start_s, replayRecording_->end_s);
    if (target < now()) {
        endPipeline(replay_);
        replay_ = newPipeline(std::make_unique<radar::ReplaySource>(replayRecording_));
        emit sessionChanged();
    }
    advanceBy(target - now());
    emit updated();
}

void RadarEngine::stopReplay() {
    if (!isReplay()) {
        return;
    }
    endPipeline(replay_);
    replayRecording_.reset();
    wallClock_.restart();
    emit sessionChanged();
    emit updated();
}

bool RadarEngine::replayFinished() const {
    return isReplay() && now() >= replayRecording_->end_s;
}

void RadarEngine::fastForward(double seconds) {
    // Simulated time runs far ahead of the wall clock here, so each step waits
    // for its classification, as it would arrive between two timer ticks when
    // running live. Otherwise the results of a long jump would all arrive at
    // the end, and be logged out of order.
    double remaining = seconds;
    while (remaining > 1e-9) {
        const double chunk = std::min(1.0, remaining);
        advanceBy(chunk);
        waitForClassifier();
        remaining -= chunk;
    }
    emit updated();
}

void RadarEngine::onTimer() {
    const double wall = static_cast<double>(wallClock_.restart()) / 1000.0;
    if (paused_ || replayFinished()) {
        return;
    }
    // Clamp so a stalled event loop (debugger, window drag) does not
    // trigger a huge burst of catch-up work.
    advanceBy(std::min(wall, 0.25) * timeScale_);
    emit updated();
}

void RadarEngine::advanceBy(double seconds) {
    double remaining = seconds;
    if (isReplay()) {
        remaining = std::min(remaining, replayRecording_->end_s - now());
    }
    while (remaining > 1e-9) {
        const double dt = std::min(kMaxStep_s, remaining);
        step(dt);
        remaining -= dt;
    }
}

void RadarEngine::step(double dt_s) {
    Pipeline& p = active();
    // The status during the sweep: settings change only between steps.
    const radar::SensorStatus status = p.sensor->status();
    const radar::SweepData sweep = p.sensor->advance(dt_s);
    if (!isReplay()) {
        recorder_.observe(sweep, status);
    }
    p.tracker.setScanPeriod(p.sensor->status().settings.rotationPeriod_s);
    p.tracker.process(sweep);
    classify(p);
    evaluateAlerts();  // every step, so events are logged when they happen
    p.recentPlots.insert(p.recentPlots.end(), sweep.plots.begin(), sweep.plots.end());
    prunePlots();
}

void RadarEngine::evaluateAlerts() {
    Pipeline& p = active();
    const double t = now();
    p.alerts.update(p.tracker.tracks(), t);
    p.system.update(p.sensor->status(), t);
    p.log.observe(p.tracker.tracks(), p.alerts.alerts(), t);
    p.log.observeSystem(p.sensor->status().settings, p.system.alarms(), t);
}

void RadarEngine::prunePlots() {
    Pipeline& p = active();
    const double cutoff =
        now() - kPlotPersistenceScans * p.sensor->status().settings.rotationPeriod_s;
    while (!p.recentPlots.empty() && p.recentPlots.front().time_s < cutoff) {
        p.recentPlots.pop_front();
    }
}
