#pragma once

#include <array>
#include <cstddef>
#include <deque>
#include <map>
#include <optional>
#include <vector>

#include "core/Tracker.h"

namespace radar {

// The inputs of the target classifier, in the order the model expects them.
// The training data is written by tools/radar_dataset with this same code,
// so the model never sees features computed differently from the ones the
// application computes.
inline constexpr std::array<const char*, 9> kFeatureNames{
    "speed_mps",           // mean speed over the window
    "speed_std_mps",       // how much the speed varies
    "accel_max_mps2",      // largest change of velocity between two updates
    "turn_rate_dps",       // mean absolute rate of change of heading
    "altitude_ft",         // latest Mode C altitude, 0 if none
    "altitude_known",      // 1 if the target has reported its altitude
    "rcs_mean_dbsm",       // mean measured radar cross section
    "rcs_std_db",          // its scan-to-scan fluctuation
    "updates",             // measurements in the window
};
inline constexpr std::size_t kFeatureCount = kFeatureNames.size();
using FeatureVector = std::array<double, kFeatureCount>;

// One radar update of a track, as far as the classifier is concerned.
struct FeatureSample {
    double time_s{0.0};
    Vec2 velocity{};
    std::optional<double> altitude_ft;
    double rcs_dbsm{0.0};
};

// Features of a window of samples, oldest first. Needs at least two.
FeatureVector computeFeatures(const std::deque<FeatureSample>& samples);

// Follows every displayed track and keeps its most recent updates.
class FeatureExtractor {
public:
    static constexpr std::size_t kWindow = 10;   // about 40 s at 15 rpm
    static constexpr std::size_t kMinSamples = 4;

    struct Changes {
        std::vector<int> updated;  // internal ids with a new update and enough samples
        std::vector<int> removed;  // internal ids of tracks that are gone
    };

    // Call after every Tracker::process().
    Changes observe(const std::vector<Track>& tracks);

    std::optional<FeatureVector> features(int internalId) const;

private:
    struct History {
        double lastUpdate_s{0.0};
        std::deque<FeatureSample> samples;
    };
    std::map<int, History> tracks_;  // by internal id
};

}  // namespace radar
