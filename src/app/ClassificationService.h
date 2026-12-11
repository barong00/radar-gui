#pragma once

#include <QObject>
#include <QString>
#include <QThread>

#include <cstdint>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include "core/RandomForest.h"
#include "core/TrackClassifier.h"
#include "core/TrackFeatures.h"

// Runs the target classifier on its own thread, so a slow model could never
// hold up the radar picture.
//
// Requests go to the worker in order, results come back in order through the
// event loop. Each pipeline of the engine (live, replay) is a separate
// session with its own track states.
class ClassificationService : public QObject {
    Q_OBJECT

public:
    struct Request {
        int trackId;  // Track::internalId
        radar::FeatureVector features;
    };
    using Result = std::pair<int, radar::Classification>;
    // time_s: the radar time the requests were submitted at.
    using ResultHandler =
        std::function<void(std::uint64_t session, double time_s, const std::vector<Result>&)>;

    struct LoadResult {
        std::shared_ptr<const radar::RandomForest> model;  // empty on failure
        QString error;
    };
    // Reads and checks a model file (a Qt path, so ":/..." resources work).
    // Loading is kept apart from prediction: nothing here runs the model.
    static LoadResult load(const QString& path);

    // The model must have passed load().
    ClassificationService(std::shared_ptr<const radar::RandomForest> model, ResultHandler handler,
                          QObject* parent = nullptr);
    ~ClassificationService() override;

    const radar::RandomForest& model() const { return *model_; }

    void submit(std::uint64_t session, double time_s, std::vector<Request> requests,
                std::vector<int> removed);
    void endSession(std::uint64_t session);

    // Blocks until every submitted request is classified and its result
    // delivered. For tests and headless rendering.
    void waitUntilIdle();

private:
    class Worker;

    std::shared_ptr<const radar::RandomForest> model_;
    ResultHandler handler_;
    QThread thread_;
    Worker* worker_;  // lives in thread_
};
