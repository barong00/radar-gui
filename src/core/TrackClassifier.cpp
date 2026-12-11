#include "core/TrackClassifier.h"

#include <algorithm>
#include <utility>

namespace radar {

const char* toString(TargetClass c) {
    switch (c) {
        case TargetClass::Aircraft:   return "Aircraft";
        case TargetClass::Helicopter: return "Helicopter";
        case TargetClass::UAV:        return "UAV";
        case TargetClass::Unknown:    return "Unknown";
    }
    return "?";
}

TargetClass classOf(TargetKind kind) {
    switch (kind) {
        case TargetKind::Airliner:
        case TargetKind::BusinessJet:
        case TargetKind::Fighter:
        case TargetKind::LightAircraft: return TargetClass::Aircraft;
        case TargetKind::Helicopter:    return TargetClass::Helicopter;
        case TargetKind::SmallDrone:
        case TargetKind::LargeDrone:    return TargetClass::UAV;
    }
    return TargetClass::Unknown;
}

std::string TrackClassifier::checkModel(const RandomForest& model) {
    if (model.featureNames().size() != kFeatureCount) {
        return "the model expects " + std::to_string(model.featureNames().size()) +
               " features, this program provides " + std::to_string(kFeatureCount);
    }
    for (std::size_t i = 0; i < kFeatureCount; ++i) {
        if (model.featureNames()[i] != kFeatureNames[i]) {
            return "feature " + std::to_string(i + 1) + " of the model is " +
                   model.featureNames()[i] + ", expected " + kFeatureNames[i];
        }
    }
    if (model.classNames().size() != kModelClassCount) {
        return "the model must have the classes Aircraft, Helicopter and UAV";
    }
    for (std::size_t c = 0; c < kModelClassCount; ++c) {
        if (model.classNames()[c] != toString(static_cast<TargetClass>(c))) {
            return "the model must have the classes Aircraft, Helicopter and UAV, in this order";
        }
    }
    return {};
}

TrackClassifier::TrackClassifier(std::shared_ptr<const RandomForest> model)
    : model_(std::move(model)) {}

Classification TrackClassifier::update(int trackId, const FeatureVector& features) {
    const std::vector<double> p = model_->predict({features.begin(), features.end()});
    State& s = tracks_[trackId];
    Classification& c = s.current;

    // Running mean for the first few, then an exponential average.
    ++c.evaluations;
    const double weight = std::max(kSmoothing, 1.0 / static_cast<double>(c.evaluations));
    for (std::size_t i = 0; i < kModelClassCount; ++i) {
        c.probabilities[i] += weight * (p[i] - c.probabilities[i]);
    }

    const auto best = static_cast<std::size_t>(
        std::max_element(c.probabilities.begin(), c.probabilities.end()) -
        c.probabilities.begin());
    const TargetClass top = static_cast<TargetClass>(best);
    const double topP = c.probabilities[best];
    const double t = threshold();

    std::optional<TargetClass> wanted;  // what the evidence of this update asks for
    int needed = kConfirmUpdates;
    if (c.targetClass == TargetClass::Unknown) {
        if (topP >= t) {
            wanted = top;
        }
    } else {
        // A clear other class goes straight there, not through Unknown.
        const double currentP = c.probabilities[static_cast<std::size_t>(c.targetClass)];
        if (top != c.targetClass && topP >= t && topP - currentP >= kSwitchMargin) {
            wanted = top;
            needed = kSwitchUpdates;
        } else if (currentP < t - kDropMargin) {
            wanted = TargetClass::Unknown;
        }
    }

    if (!wanted) {
        s.candidate.reset();
        s.candidateUpdates = 0;
    } else {
        s.candidateUpdates = s.candidate == wanted ? s.candidateUpdates + 1 : 1;
        s.candidate = wanted;
        if (s.candidateUpdates >= needed) {
            c.targetClass = *wanted;
            s.candidate.reset();
            s.candidateUpdates = 0;
        }
    }

    c.bestGuess = top;
    c.confidence = c.targetClass == TargetClass::Unknown
                       ? topP
                       : c.probabilities[static_cast<std::size_t>(c.targetClass)];
    return c;
}

}  // namespace radar
