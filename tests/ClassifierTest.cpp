#include <gtest/gtest.h>

#include <cmath>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>

#include "core/RandomForest.h"
#include "core/Simulator.h"
#include "core/TrackClassifier.h"
#include "core/TrackFeatures.h"
#include "core/Tracker.h"

using namespace radar;

namespace {

std::optional<RandomForest> readText(const std::string& text, std::string& error) {
    std::istringstream in(text);
    return RandomForest::read(in, error);
}

RandomForest trainedModel() {
    std::ifstream in(RADAR_MODEL_FILE);
    std::string error;
    auto model = RandomForest::read(in, error);
    EXPECT_TRUE(model) << error;
    return model ? std::move(*model) : RandomForest{};
}

// A one-split forest with the real feature names: speed_mps <= 100 gives
// `slow`, else `fast` (probabilities of Aircraft, Helicopter, UAV).
std::shared_ptr<const RandomForest> tinyModel(const std::string& slow, const std::string& fast,
                                              double threshold = 0.6) {
    std::string text = "radar-forest,1\nfeatures";
    for (const char* name : kFeatureNames) {
        text += std::string(",") + name;
    }
    text += "\nclasses,Aircraft,Helicopter,UAV\nunknown_threshold," + std::to_string(threshold) +
            "\ntree,3\n0,100,1,2\nL," + slow + "\nL," + fast + "\nend\n";
    std::string error;
    auto model = readText(text, error);
    EXPECT_TRUE(model) << error;
    return std::make_shared<const RandomForest>(std::move(*model));
}

FeatureVector withSpeed(double speed) {
    FeatureVector f{};
    f[0] = speed;
    return f;
}

std::deque<FeatureSample> straightLine(int n, double speed, double heading) {
    std::deque<FeatureSample> s;
    for (int i = 0; i < n; ++i) {
        s.push_back({4.0 * i, toCartesian({speed, heading}), 12'000.0, 10.0});
    }
    return s;
}

}  // namespace

// ------------------------------------------------------------------ model

TEST(RandomForest, TrainedModelLoadsAndFitsThisProgram) {
    const RandomForest model = trainedModel();
    EXPECT_GT(model.treeCount(), 10u);
    EXPECT_EQ(TrackClassifier::checkModel(model), "");
    EXPECT_GT(model.unknownThreshold(), 1.0 / 3.0);
    EXPECT_LT(model.unknownThreshold(), 1.0);
}

TEST(RandomForest, GivesTheSameProbabilitiesAsScikitLearn) {
    const RandomForest model = trainedModel();
    std::ifstream in(RADAR_REFERENCE_FILE);
    ASSERT_TRUE(in) << RADAR_REFERENCE_FILE;
    std::string line;
    std::getline(in, line);  // header
    int rows = 0;
    while (std::getline(in, line)) {
        std::vector<double> values;
        std::istringstream fields(line);
        std::string field;
        while (std::getline(fields, field, ',')) {
            values.push_back(std::stod(field));
        }
        ASSERT_EQ(values.size(), kFeatureCount + kModelClassCount);
        const std::vector<double> x(values.begin(), values.begin() + kFeatureCount);
        const std::vector<double> p = model.predict(x);
        for (std::size_t c = 0; c < kModelClassCount; ++c) {
            EXPECT_NEAR(p[c], values[kFeatureCount + c], 1e-9) << "row " << rows;
        }
        ++rows;
    }
    EXPECT_GE(rows, 100);
}

TEST(RandomForest, RejectsDamagedModels) {
    const std::string head =
        "radar-forest,1\nfeatures,a,b\nclasses,X,Y\nunknown_threshold,0.5\n";
    std::string error;
    EXPECT_TRUE(readText(head + "tree,3\n1,0.5,1,2\nL,1,0\nL,0,1\nend\n", error)) << error;

    EXPECT_FALSE(readText("", error));
    EXPECT_FALSE(readText("radar-forest,2\n", error));
    EXPECT_FALSE(readText(head + "end\n", error));                               // no trees
    EXPECT_FALSE(readText(head + "tree,3\n1,0.5,1,2\nL,1,0\nL,0,1\n", error));   // no end
    EXPECT_FALSE(readText(head + "tree,3\n1,0.5,0,2\nL,1,0\nL,0,1\nend\n", error));  // loop
    EXPECT_FALSE(readText(head + "tree,3\n1,0.5,1,3\nL,1,0\nL,0,1\nend\n", error));  // out of range
    EXPECT_FALSE(readText(head + "tree,3\n2,0.5,1,2\nL,1,0\nL,0,1\nend\n", error));  // no feature 2
    EXPECT_FALSE(readText(head + "tree,3\n1,nan,1,2\nL,1,0\nL,0,1\nend\n", error));
    EXPECT_FALSE(readText(head + "tree,3\n1,0.5,1,2\nL,0.7,0\nL,0,1\nend\n", error));  // sum != 1
    EXPECT_NE(error.find("line"), std::string::npos);

    // Well formed, but not for this program.
    auto other = readText(head + "tree,1\nL,1,0\nend\n", error);
    ASSERT_TRUE(other);
    EXPECT_NE(TrackClassifier::checkModel(*other), "");
}

// --------------------------------------------------------------- features

TEST(TrackFeatures, StraightAndLevelFlight) {
    const FeatureVector f = computeFeatures(straightLine(6, 200.0, 45.0));
    EXPECT_NEAR(f[0], 200.0, 1e-9);  // speed
    EXPECT_NEAR(f[1], 0.0, 1e-9);    // speed std
    EXPECT_NEAR(f[2], 0.0, 1e-9);    // acceleration
    EXPECT_NEAR(f[3], 0.0, 1e-9);    // turn rate
    EXPECT_EQ(f[4], 12'000.0);
    EXPECT_EQ(f[5], 1.0);
    EXPECT_NEAR(f[6], 10.0, 1e-9);
    EXPECT_NEAR(f[7], 0.0, 1e-9);
    EXPECT_EQ(f[8], 6.0);
}

TEST(TrackFeatures, TurnWithoutAltitudeAndFluctuatingEcho) {
    std::deque<FeatureSample> s;
    for (int i = 0; i < 5; ++i) {
        // 3 deg/s turn at 50 m/s, no Mode C, RCS alternating 0 and 4 dBsm.
        s.push_back({4.0 * i, toCartesian({50.0, 12.0 * i}), std::nullopt, (i % 2) * 4.0});
    }
    const FeatureVector f = computeFeatures(s);
    EXPECT_NEAR(f[3], 3.0, 1e-9);
    EXPECT_NEAR(f[2], 50.0 * 2.0 * std::sin(6.0 * 3.14159265358979 / 180.0) / 4.0, 1e-6);
    EXPECT_EQ(f[4], 0.0);
    EXPECT_EQ(f[5], 0.0);
    EXPECT_NEAR(f[6], 1.6, 1e-9);
    EXPECT_GT(f[7], 1.5);
}

TEST(TrackFeatures, ExtractorWaitsForEnoughUpdatesAndKeepsAWindow) {
    FeatureExtractor extractor;
    Track t;
    t.internalId = 7;
    t.trackNumber = 1;
    t.status = TrackStatus::Confirmed;
    t.velocity = {100.0, 0.0};
    std::vector<Track> tracks{t};
    for (std::size_t i = 1; i <= FeatureExtractor::kWindow + 5; ++i) {
        tracks[0].lastUpdate_s = 4.0 * static_cast<double>(i);
        const auto changes = extractor.observe(tracks);
        EXPECT_EQ(changes.updated.size(), i >= FeatureExtractor::kMinSamples ? 1u : 0u) << i;
        // Without a new measurement nothing is reported.
        EXPECT_TRUE(extractor.observe(tracks).updated.empty());
    }
    EXPECT_EQ((*extractor.features(7))[8], static_cast<double>(FeatureExtractor::kWindow));

    tracks.clear();
    const auto changes = extractor.observe(tracks);
    EXPECT_EQ(changes.removed, std::vector<int>{7});
    EXPECT_FALSE(extractor.features(7));
}

// ---------------------------------------------------------- classification

TEST(TrackClassifier, NeedsTwoConfidentUpdatesThenStays) {
    TrackClassifier c(tinyModel("0.1,0.8,0.1", "0.9,0.05,0.05"));
    EXPECT_EQ(c.update(1, withSpeed(50)).targetClass, TargetClass::Unknown);
    const Classification second = c.update(1, withSpeed(50));
    EXPECT_EQ(second.targetClass, TargetClass::Helicopter);
    EXPECT_NEAR(second.confidence, 0.8, 1e-12);

    // One fast update does not change the class ...
    EXPECT_EQ(c.update(1, withSpeed(300)).targetClass, TargetClass::Helicopter);
    EXPECT_EQ(c.update(1, withSpeed(50)).targetClass, TargetClass::Helicopter);
    // ... but repeated evidence does. On the way the class may be Unknown for
    // a while (neither class is sure enough), but it never flickers.
    TargetClass last = TargetClass::Helicopter;
    int changes = 0;
    int firstChange = 0;
    for (int i = 1; i <= 20; ++i) {
        const TargetClass now = c.update(1, withSpeed(300)).targetClass;
        if (now != last) {
            ++changes;
            firstChange = firstChange == 0 ? i : firstChange;
        }
        last = now;
    }
    EXPECT_EQ(last, TargetClass::Aircraft);
    EXPECT_LE(changes, 2);
    EXPECT_GE(firstChange, TrackClassifier::kConfirmUpdates);
}

TEST(TrackClassifier, FallsBackToUnknownWhenTheEvidenceGoes) {
    // Slow: helicopter. Fast: nobody knows.
    TrackClassifier c(tinyModel("0.1,0.8,0.1", "0.34,0.33,0.33"));
    c.update(1, withSpeed(50));
    ASSERT_EQ(c.update(1, withSpeed(50)).targetClass, TargetClass::Helicopter);
    int updates = 0;
    TargetClass last = TargetClass::Helicopter;
    while (last == TargetClass::Helicopter && updates < 20) {
        last = c.update(1, withSpeed(300)).targetClass;
        ++updates;
    }
    EXPECT_EQ(last, TargetClass::Unknown);
    EXPECT_GE(updates, TrackClassifier::kConfirmUpdates);
}

TEST(TrackClassifier, UnsureModelGivesUnknown) {
    TrackClassifier c(tinyModel("0.45,0.35,0.2", "0.45,0.35,0.2"));
    for (int i = 0; i < 10; ++i) {
        const Classification r = c.update(3, withSpeed(50));
        EXPECT_EQ(r.targetClass, TargetClass::Unknown);
        EXPECT_EQ(r.bestGuess, TargetClass::Aircraft);
        EXPECT_NEAR(r.confidence, 0.45, 1e-12);
    }
}

TEST(TrackClassifier, TracksAreIndependent) {
    TrackClassifier c(tinyModel("0.05,0.05,0.9", "0.9,0.05,0.05"));
    for (int i = 0; i < 3; ++i) {
        c.update(1, withSpeed(50));
        c.update(2, withSpeed(300));
    }
    EXPECT_EQ(c.update(1, withSpeed(50)).targetClass, TargetClass::UAV);
    EXPECT_EQ(c.update(2, withSpeed(300)).targetClass, TargetClass::Aircraft);
    c.forget(1);
    EXPECT_EQ(c.update(1, withSpeed(50)).evaluations, 1);
}

// The trained model on the default scenario, through the real simulator,
// tracker and feature extractor. The scenario is not one of the training
// scenarios, but it is simulated by the same code: this checks the plumbing
// and the model together, not real-world accuracy.
TEST(TrackClassifier, ClassifiesTheDefaultScenario) {
    auto model = std::make_shared<const RandomForest>(trainedModel());
    Simulator sim(RadarParams{}, defaultScenario(), 2026);
    Tracker tracker;
    FeatureExtractor extractor;
    TrackClassifier classifier(model);
    std::map<int, Classification> latest;
    for (int i = 0; i < 6000; ++i) {  // 5 minutes
        tracker.process(sim.advance(0.05));
        const auto changes = extractor.observe(tracker.tracks());
        for (int id : changes.updated) {
            latest[id] = classifier.update(id, *extractor.features(id));
        }
    }

    int classified = 0;
    int right = 0;
    for (const Track& t : tracker.tracks()) {
        const auto it = latest.find(t.internalId);
        if (!t.isDisplayed() || it == latest.end() ||
            it->second.targetClass == TargetClass::Unknown) {
            continue;
        }
        double best = 2'000.0;
        std::optional<TargetKind> kind;
        for (const TruthTarget& tgt : sim.groundTruth()) {
            const double d = (tgt.position - t.position).norm();
            if (d < best) {
                best = d;
                kind = tgt.kind;
            }
        }
        if (kind) {
            ++classified;
            right += classOf(*kind) == it->second.targetClass ? 1 : 0;
        }
    }
    EXPECT_GE(classified, 8);
    EXPECT_GE(right, classified * 3 / 4) << right << " of " << classified;
}
