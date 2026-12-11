// Writes the synthetic training data for the target classifier.
//
// Each seed is one simulated scenario: a mix of aircraft, helicopters and
// UAVs with deliberately overlapping speeds, altitudes and radar cross
// sections. The simulator and the tracker run exactly as in the application,
// and the features are computed by the same FeatureExtractor. Ground truth is
// used only for the label. ml/train.py splits the rows by seed, so training
// and test data never come from the same scenario.
//
// THE DATA IS SIMULATED. It is not, and does not resemble in detail, data
// from any real radar.
//
//   radar_dataset <first seed> <last seed> [minutes=12] > dataset.csv
//
// With a model it evaluates the classifier as the application runs it
// (smoothing, hysteresis, Unknown) on whole tracks instead of writing data:
//
//   radar_dataset <first seed> <last seed> <minutes> <model.forest>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <limits>
#include <map>
#include <random>
#include <vector>

#include "core/Simulator.h"
#include "core/TrackClassifier.h"
#include "core/TrackFeatures.h"
#include "core/Tracker.h"
#include "core/Units.h"

using namespace radar;

namespace {

constexpr int kTargetsPerScenario = 15;
constexpr double kMatch_m = 1'500.0;
constexpr int kRowEveryUpdates = 3;  // consecutive rows of a track are nearly the same

struct Range {
    double lo;
    double hi;
};

struct KindModel {
    TargetKind kind;
    Range speed_mps;
    Range altitude_ft;
    Range rcs_m2;  // drawn log-uniformly
    double fluctuation_db;
    double transponder;  // probability of an SSR transponder
    double turning;      // probability of turning at some point
    Range turnRate_dps;
};

// Overlaps are deliberate: a light aircraft is as slow as a fast helicopter,
// a large drone as big on radar as a small aircraft, and a helicopter or a
// drone may fly without a transponder.
const KindModel kKinds[] = {
    {TargetKind::Airliner, {170, 250}, {15'000, 40'000}, {10, 100}, 2.0, 0.95, 0.2, {1, 3}},
    {TargetKind::BusinessJet, {140, 240}, {8'000, 45'000}, {2, 10}, 2.0, 0.95, 0.2, {1, 3}},
    {TargetKind::Fighter, {180, 450}, {500, 35'000}, {1, 5}, 2.5, 0.7, 0.6, {2, 12}},
    {TargetKind::LightAircraft, {40, 85}, {1'000, 9'000}, {1, 5}, 2.0, 0.8, 0.3, {1, 4}},
    {TargetKind::Helicopter, {15, 80}, {200, 5'000}, {2, 20}, 4.0, 0.85, 0.5, {1, 6}},
    {TargetKind::SmallDrone, {10, 40}, {150, 2'000}, {0.005, 0.2}, 3.0, 0.05, 0.6, {2, 10}},
    {TargetKind::LargeDrone, {35, 100}, {3'000, 25'000}, {0.3, 3}, 2.5, 0.5, 0.5, {0.5, 3}},
};

double uniform(std::mt19937& rng, Range r) {
    return std::uniform_real_distribution<double>(r.lo, r.hi)(rng);
}

bool chance(std::mt19937& rng, double p) { return std::bernoulli_distribution(p)(rng); }

const KindModel& pickKind(std::mt19937& rng) {
    // Balanced classes: first the class, then a kind of that class.
    const int c = std::uniform_int_distribution<int>(0, 2)(rng);
    std::vector<const KindModel*> kinds;
    for (const KindModel& k : kKinds) {
        if (static_cast<int>(classOf(k.kind)) == c) {
            kinds.push_back(&k);
        }
    }
    return *kinds[std::uniform_int_distribution<std::size_t>(0, kinds.size() - 1)(rng)];
}

Scenario randomScenario(std::mt19937& rng) {
    Scenario s;
    s.minimumTraffic = 0;
    for (int i = 0; i < kTargetsPerScenario; ++i) {
        const KindModel& k = pickKind(rng);
        TargetSpec t;
        t.kind = k.kind;
        t.start = {uniform(rng, {10'000, 130'000}), uniform(rng, {0, 360})};
        t.heading_deg = uniform(rng, {0, 360});
        t.speed_mps = uniform(rng, k.speed_mps);
        t.altitude_ft = uniform(rng, k.altitude_ft);
        t.rcs_m2 = std::exp(uniform(rng, {std::log(k.rcs_m2.lo), std::log(k.rcs_m2.hi)}));
        t.rcsFluctuation_db = k.fluctuation_db;
        if (chance(rng, k.transponder)) {
            t.squawk = static_cast<std::uint16_t>(std::uniform_int_distribution<int>(1000, 6777)(rng));
        }
        if (chance(rng, k.turning)) {
            const double sign = chance(rng, 0.5) ? 1.0 : -1.0;
            t.turnRate_dps = sign * uniform(rng, k.turnRate_dps);
            t.turnStart_s = uniform(rng, {0, 400});
            t.turnEnd_s = t.turnStart_s + uniform(rng, {20, 400});
        }
        s.targets.push_back(t);
    }
    return s;
}

// Every 30 s, the reported class of each correctly matched track against
// the truth. Rows: true class; columns: Aircraft, Helicopter, UAV, Unknown.
int evaluate(int first, int last, double minutes, const char* modelPath) {
    std::ifstream in(modelPath);
    std::string error;
    auto forest = RandomForest::read(in, error);
    if (!forest || !TrackClassifier::checkModel(*forest).empty()) {
        std::fprintf(stderr, "cannot use %s: %s\n", modelPath, error.c_str());
        return 1;
    }
    auto model = std::make_shared<const RandomForest>(std::move(*forest));
    long matrix[3][4] = {};
    long pending = 0;
    constexpr double dt = 0.05;
    for (int seed = first; seed <= last; ++seed) {
        std::mt19937 rng(static_cast<std::uint32_t>(seed) * 7919u + 17u);
        Simulator sim(RadarParams{}, randomScenario(rng), static_cast<std::uint32_t>(seed));
        Tracker tracker;
        FeatureExtractor extractor;
        TrackClassifier classifier(model);
        std::map<int, Classification> latest;
        const long steps = std::lround(minutes * 60.0 / dt);
        for (long i = 1; i <= steps; ++i) {
            tracker.process(sim.advance(dt));
            const auto changes = extractor.observe(tracker.tracks());
            for (int id : changes.removed) {
                classifier.forget(id);
                latest.erase(id);
            }
            for (int id : changes.updated) {
                latest[id] = classifier.update(id, *extractor.features(id));
            }
            if (i % 600 != 0) {
                continue;
            }
            for (const Track& t : tracker.tracks()) {
                if (!t.isDisplayed()) {
                    continue;
                }
                const TruthTarget* label = nullptr;
                double best = kMatch_m;
                for (const TruthTarget& tgt : sim.groundTruth()) {
                    const double d = (tgt.position - t.position).norm();
                    if (d < best) {
                        best = d;
                        label = &tgt;
                    }
                }
                if (label == nullptr) {
                    continue;
                }
                const auto it = latest.find(t.internalId);
                if (it == latest.end()) {
                    ++pending;
                    continue;
                }
                ++matrix[static_cast<int>(classOf(label->kind))]
                        [static_cast<int>(it->second.targetClass)];
            }
        }
    }
    std::printf("true \\ reported: Aircraft, Helicopter, UAV, Unknown\n");
    long total = 0;
    long right = 0;
    long answered = 0;
    for (int r = 0; r < 3; ++r) {
        std::printf("%-10s", toString(static_cast<TargetClass>(r)));
        for (int c = 0; c < 4; ++c) {
            std::printf(" %6ld", matrix[r][c]);
            total += matrix[r][c];
            answered += c < 3 ? matrix[r][c] : 0;
        }
        right += matrix[r][r];
        std::printf("\n");
    }
    std::printf("track-samples: %ld classified, %ld not yet (too few updates)\n", total, pending);
    std::printf("answered: %.1f %%, right when answered: %.1f %%\n",
                100.0 * static_cast<double>(answered) / static_cast<double>(total),
                100.0 * static_cast<double>(right) / static_cast<double>(answered));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: radar_dataset <first seed> <last seed> [minutes=12]\n");
        return 2;
    }
    const int first = std::atoi(argv[1]);
    const int last = std::atoi(argv[2]);
    const double minutes = argc > 3 ? std::atof(argv[3]) : 12.0;
    if (argc > 4) {
        return evaluate(first, last, minutes, argv[4]);
    }
    constexpr double dt = 0.05;

    std::printf("seed,track,kind,label");
    for (const char* name : kFeatureNames) {
        std::printf(",%s", name);
    }
    std::printf("\n");

    for (int seed = first; seed <= last; ++seed) {
        std::mt19937 rng(static_cast<std::uint32_t>(seed) * 7919u + 17u);
        Simulator sim(RadarParams{}, randomScenario(rng), static_cast<std::uint32_t>(seed));
        Tracker tracker;
        FeatureExtractor extractor;
        std::map<int, int> updates;  // per track
        const long steps = std::lround(minutes * 60.0 / dt);
        for (long i = 0; i < steps; ++i) {
            tracker.process(sim.advance(dt));
            const FeatureExtractor::Changes changes = extractor.observe(tracker.tracks());
            if (changes.updated.empty()) {
                continue;
            }
            const auto truth = sim.groundTruth();
            for (const Track& t : tracker.tracks()) {
                if (std::find(changes.updated.begin(), changes.updated.end(), t.internalId) ==
                        changes.updated.end() ||
                    ++updates[t.internalId] % kRowEveryUpdates != 0) {
                    continue;
                }
                // Label by the nearest target; skip if two are close (a
                // swapped or merged track would get a wrong label).
                double best = std::numeric_limits<double>::max();
                double second = best;
                const TruthTarget* label = nullptr;
                for (const TruthTarget& tgt : truth) {
                    const double d = (tgt.position - t.position).norm();
                    if (d < best) {
                        second = best;
                        best = d;
                        label = &tgt;
                    } else if (d < second) {
                        second = d;
                    }
                }
                if (label == nullptr || best > kMatch_m || second < 2.0 * kMatch_m) {
                    continue;  // a false track or an ambiguous one
                }
                const FeatureVector f = *extractor.features(t.internalId);
                std::printf("%d,%d,%d,%s", seed, t.internalId, static_cast<int>(label->kind),
                            toString(classOf(label->kind)));
                for (double v : f) {
                    std::printf(",%.9g", v);
                }
                std::printf("\n");
            }
        }
    }
    return 0;
}
