#include <gtest/gtest.h>

#include <memory>
#include <sstream>

#include "core/Recording.h"
#include "core/Simulator.h"
#include "core/Tracker.h"

using namespace radar;

namespace {

// Runs a simulator in fixed steps and records it; the fault and the new
// settings in the middle must be replayed too.
Recording recordScenario(std::vector<std::vector<Track>>* tracksPerScan = nullptr) {
    Simulator sim(RadarParams{}, defaultScenario(), 7);
    Tracker tracker;
    Recorder recorder;
    for (int i = 0; i < 1200; ++i) {  // 60 s
        if (i == 400) {
            sim.simulateFault(Subsystem::Transmitter, Health::Degraded);
        }
        if (i == 800) {
            RadarSettings s = sim.status().settings;
            s.rotationPeriod_s = sim.capabilities().rotationPeriods_s.back();
            sim.configure(s);
            tracker.setScanPeriod(s.rotationPeriod_s);
        }
        const SensorStatus status = sim.status();
        const SweepData sweep = sim.advance(0.05);
        recorder.observe(sweep, status);
        tracker.process(sweep);
        if (tracksPerScan != nullptr && i % 80 == 79) {
            tracksPerScan->push_back(tracker.tracks());
        }
    }
    return recorder.recording();
}

std::string toText(const Recording& r) {
    std::ostringstream out;
    writeRecording(out, r);
    return out.str();
}

std::optional<Recording> fromText(const std::string& text, std::string& error) {
    std::istringstream in(text);
    return readRecording(in, error);
}

}  // namespace

TEST(Recording, KeepsOnlyChangesOfState) {
    const Recording r = recordScenario();
    ASSERT_EQ(r.states.size(), 3u);
    EXPECT_EQ(r.states[1].status.of(Subsystem::Transmitter), Health::Degraded);
    EXPECT_NEAR(r.states[1].time_s, 20.0, 1e-9);
    EXPECT_NEAR(r.end_s, 60.0, 1e-9);
    EXPECT_GT(r.plots.size(), 100u);
}

TEST(Recording, SurvivesTheFileFormatExactly) {
    const Recording r = recordScenario();
    std::string error;
    const auto back = fromText(toText(r), error);
    ASSERT_TRUE(back) << error;
    EXPECT_EQ(back->start_s, r.start_s);
    EXPECT_EQ(back->end_s, r.end_s);
    ASSERT_EQ(back->states.size(), r.states.size());
    for (std::size_t i = 0; i < r.states.size(); ++i) {
        EXPECT_EQ(back->states[i].status, r.states[i].status);
        EXPECT_EQ(back->states[i].antennaBearing_deg, r.states[i].antennaBearing_deg);
    }
    ASSERT_EQ(back->plots.size(), r.plots.size());
    for (std::size_t i = 0; i < r.plots.size(); ++i) {
        const Plot& a = r.plots[i];
        const Plot& b = back->plots[i];
        EXPECT_EQ(a.time_s, b.time_s);
        EXPECT_EQ(a.polar.range_m, b.polar.range_m);
        EXPECT_EQ(a.polar.bearing_deg, b.polar.bearing_deg);
        EXPECT_EQ(a.rcs_dbsm, b.rcs_dbsm);
        ASSERT_EQ(a.iff.has_value(), b.iff.has_value());
        if (a.iff) {
            EXPECT_EQ(a.iff->mode3a, b.iff->mode3a);
            EXPECT_EQ(a.iff->altitude_ft, b.iff->altitude_ft);
            EXPECT_EQ(a.iff->mode5Valid, b.iff->mode5Valid);
        }
    }
}

TEST(Recording, ReplayGivesTheSameTracks) {
    std::vector<std::vector<Track>> live;
    const auto recording = std::make_shared<const Recording>(recordScenario(&live));

    ReplaySource replay(recording);
    Tracker tracker;
    std::size_t scan = 0;
    for (int i = 0; i < 1200; ++i) {
        const SweepData sweep = replay.advance(0.05);
        tracker.setScanPeriod(replay.status().settings.rotationPeriod_s);
        tracker.process(sweep);
        if (i % 80 == 79) {
            const auto& expected = live[scan++];
            ASSERT_EQ(tracker.tracks().size(), expected.size());
            for (std::size_t t = 0; t < expected.size(); ++t) {
                EXPECT_EQ(tracker.tracks()[t].trackNumber, expected[t].trackNumber);
                EXPECT_EQ(tracker.tracks()[t].position.x, expected[t].position.x);
                EXPECT_EQ(tracker.tracks()[t].position.y, expected[t].position.y);
            }
        }
    }
    EXPECT_EQ(replay.status(), recording->states.back().status);
    // At the end, time stops.
    EXPECT_TRUE(replay.advance(1.0).plots.empty());
    EXPECT_EQ(replay.currentTime(), recording->end_s);
}

TEST(Recording, AntennaBearingFollowsTheRecordedRotation) {
    const auto recording = std::make_shared<const Recording>(recordScenario());
    ReplaySource replay(recording);
    Simulator sim(RadarParams{}, defaultScenario(), 7);
    for (int i = 0; i < 200; ++i) {
        replay.advance(0.05);
        sim.advance(0.05);
    }
    EXPECT_NEAR(bearingDifference(replay.antennaBearing(), sim.antennaBearing()), 0.0, 1e-6);
}

TEST(Recording, KeepsOnlyTheMostRecentPart) {
    Simulator sim(RadarParams{}, defaultScenario(), 3);
    Recorder recorder(30.0);
    sim.simulateFault(Subsystem::Receiver, Health::Degraded);
    for (int i = 0; i < 1200; ++i) {
        const SensorStatus status = sim.status();
        recorder.observe(sim.advance(0.05), status);
        if (i == 100) {
            sim.simulateFault(Subsystem::Receiver, Health::Ok);
        }
    }
    const Recording& r = recorder.recording();
    EXPECT_NEAR(r.start_s, 30.0, 1e-6);
    EXPECT_GT(r.plots.front().time_s, r.start_s);
    // The state in force at the new start is kept.
    ASSERT_EQ(r.states.size(), 1u);
    EXPECT_EQ(r.states.front().status.of(Subsystem::Receiver), Health::Ok);
}

TEST(Recording, RejectsDamagedFiles) {
    const std::string good = toText(recordScenario());
    std::string error;
    ASSERT_TRUE(fromText(good, error));

    EXPECT_FALSE(fromText("", error));
    EXPECT_FALSE(fromText("hello\n", error));
    EXPECT_EQ(error, "This is not a radar recording of version 2.");

    // Cut off: no end record.
    EXPECT_FALSE(fromText(good.substr(0, good.size() / 2), error));

    const auto replaced = [&](const std::string& from, const std::string& to) {
        std::string text = good;
        const auto at = text.find(from);
        EXPECT_NE(at, std::string::npos) << from;
        return text.replace(at, from.size(), to);
    };
    EXPECT_FALSE(fromText(replaced("\nplot,", "\nplot,nan,"), error));
    EXPECT_FALSE(fromText(replaced("\nplot,", "\nplot,1e300,"), error));
    EXPECT_FALSE(fromText(replaced("\nstate,", "\nstate,x,"), error));
    EXPECT_FALSE(fromText(replaced("\nend,", "\nbogus,1\nend,"), error));
    EXPECT_FALSE(fromText(good + "plot,1,1,1,1,1\n", error));  // after the end
    EXPECT_NE(error.find("Line"), std::string::npos);
}
