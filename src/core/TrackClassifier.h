#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "core/RandomForest.h"
#include "core/TrackFeatures.h"
#include "core/Types.h"

namespace radar {

// The type of a target as the classifier reports it. Not the same as its
// identity (friend, hostile ...): a helicopter can be either.
enum class TargetClass : std::uint8_t { Aircraft, Helicopter, UAV, Unknown };
inline constexpr std::size_t kModelClassCount = 3;  // all but Unknown

const char* toString(TargetClass c);

// The class a simulated target really belongs to (the training label).
TargetClass classOf(TargetKind kind);

struct Classification {
    TargetClass targetClass{TargetClass::Unknown};
    // Smoothed probability of the reported class. For Unknown: of the most
    // likely class, which was not likely enough.
    double confidence{0.0};
    TargetClass bestGuess{TargetClass::Unknown};
    std::array<double, kModelClassCount> probabilities{};  // smoothed
    int evaluations{0};
};

// Turns the model's predictions for each track into a stable classification.
//
// One prediction is noisy: a single scan with a strong echo or a turn can tip
// it. So the probabilities are averaged over the track's recent updates, and
// the reported class changes only on clear and repeated evidence:
//   - from Unknown to a class: the class reaches the threshold twice in a row;
//   - to another class: it leads by kSwitchMargin, kSwitchUpdates times in a row;
//   - back to Unknown: the class falls kDropMargin below the threshold,
//     twice in a row, and no other class is clear enough to switch to.
// Below the threshold the answer is Unknown: the model is not sure enough.
//
// Qt-free and single-threaded; RadarEngine runs it on a worker thread.
class TrackClassifier {
public:
    static constexpr double kSmoothing = 0.3;  // weight of a new prediction
    static constexpr int kConfirmUpdates = 2;
    static constexpr int kSwitchUpdates = 3;
    static constexpr double kSwitchMargin = 0.15;
    static constexpr double kDropMargin = 0.1;

    // Checks that the model has the inputs and outputs this code provides.
    // Returns an error message, or an empty string if it fits.
    static std::string checkModel(const RandomForest& model);

    // The model must pass checkModel().
    explicit TrackClassifier(std::shared_ptr<const RandomForest> model);

    Classification update(int trackId, const FeatureVector& features);
    void forget(int trackId) { tracks_.erase(trackId); }
    void clear() { tracks_.clear(); }
    double threshold() const { return model_->unknownThreshold(); }

private:
    struct State {
        Classification current;
        std::optional<TargetClass> candidate;
        int candidateUpdates{0};
    };

    std::shared_ptr<const RandomForest> model_;
    std::map<int, State> tracks_;
};

}  // namespace radar
