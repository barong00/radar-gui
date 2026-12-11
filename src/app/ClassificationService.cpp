#include "app/ClassificationService.h"

#include <QCoreApplication>
#include <QFile>

#include <map>
#include <sstream>
#include <string>

// Owns the per-track state. Touched only on the worker thread.
class ClassificationService::Worker : public QObject {
public:
    explicit Worker(std::shared_ptr<const radar::RandomForest> model) : model_(std::move(model)) {}

    std::vector<Result> classify(std::uint64_t session, const std::vector<Request>& requests,
                                 const std::vector<int>& removed) {
        radar::TrackClassifier& classifier = sessions_.try_emplace(session, model_).first->second;
        for (int id : removed) {
            classifier.forget(id);
        }
        std::vector<Result> results;
        results.reserve(requests.size());
        for (const Request& r : requests) {
            results.emplace_back(r.trackId, classifier.update(r.trackId, r.features));
        }
        return results;
    }

    void endSession(std::uint64_t session) { sessions_.erase(session); }

private:
    std::shared_ptr<const radar::RandomForest> model_;
    std::map<std::uint64_t, radar::TrackClassifier> sessions_;
};

ClassificationService::LoadResult ClassificationService::load(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {nullptr, QString("cannot open %1: %2").arg(path, file.errorString())};
    }
    const QByteArray bytes = file.readAll();
    std::istringstream text(std::string(bytes.constData(), static_cast<std::size_t>(bytes.size())));
    std::string error;
    auto forest = radar::RandomForest::read(text, error);
    if (!forest) {
        return {nullptr, QString("%1: %2").arg(path, QString::fromStdString(error))};
    }
    const std::string mismatch = radar::TrackClassifier::checkModel(*forest);
    if (!mismatch.empty()) {
        return {nullptr, QString("%1: %2").arg(path, QString::fromStdString(mismatch))};
    }
    return {std::make_shared<const radar::RandomForest>(std::move(*forest)), {}};
}

ClassificationService::ClassificationService(std::shared_ptr<const radar::RandomForest> model,
                                             ResultHandler handler, QObject* parent)
    : QObject(parent), model_(std::move(model)), handler_(std::move(handler)),
      worker_(new Worker(model_)) {
    worker_->moveToThread(&thread_);
    connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
    thread_.setObjectName("classifier");
    thread_.start(QThread::LowPriority);
}

ClassificationService::~ClassificationService() {
    thread_.quit();
    thread_.wait();
}

void ClassificationService::submit(std::uint64_t session, double time_s,
                                   std::vector<Request> requests, std::vector<int> removed) {
    Worker* worker = worker_;
    QMetaObject::invokeMethod(
        worker_,
        [this, worker, session, time_s, requests = std::move(requests), removed = std::move(removed)] {
            std::vector<Result> results = worker->classify(session, requests, removed);
            if (results.empty()) {
                return;
            }
            // Back to the owner's thread. Dropped if the service is gone by then.
            QMetaObject::invokeMethod(
                this, [this, session, time_s, results = std::move(results)] { handler_(session, time_s, results); },
                Qt::QueuedConnection);
        },
        Qt::QueuedConnection);
}

void ClassificationService::endSession(std::uint64_t session) {
    Worker* worker = worker_;
    QMetaObject::invokeMethod(worker_, [worker, session] { worker->endSession(session); },
                              Qt::QueuedConnection);
}

void ClassificationService::waitUntilIdle() {
    QMetaObject::invokeMethod(worker_, [] {}, Qt::BlockingQueuedConnection);
    QCoreApplication::sendPostedEvents(this, QEvent::MetaCall);
}
