#include <gtest/gtest.h>

#include <cmath>

#include "core/Simulator.h"
#include "core/Tracker.h"

using namespace radar;

namespace {

constexpr double kScan = 4.0;

Plot plotAt(double t, Vec2 pos) {
    Plot p;
    p.time_s = t;
    p.position = pos;
    p.polar = toPolar(pos);
    return p;
}

SweepData sweepWith(double t, std::vector<Plot> plots) {
    SweepData s;
    s.startTime_s = t;
    s.endTime_s = t;
    s.plots = std::move(plots);
    return s;
}

// Feeds a perfect constant-velocity target, one plot per scan.
Tracker trackStraightLine(int scans, Vec2 start, Vec2 velocity) {
    Tracker tracker;
    for (int k = 0; k < scans; ++k) {
        const double t = k * kScan;
        tracker.process(sweepWith(t, {plotAt(t, start + velocity * t)}));
    }
    return tracker;
}

std::vector<const Track*> displayed(const Tracker& tr) {
    std::vector<const Track*> out;
    for (const auto& t : tr.tracks()) {
        if (t.isDisplayed()) {
            out.push_back(&t);
        }
    }
    return out;
}

}  // namespace

TEST(Tracker, SinglePlotCreatesHiddenTentativeTrack) {
    Tracker tr;
    tr.process(sweepWith(0.0, {plotAt(0.0, {10'000, 10'000})}));
    ASSERT_EQ(tr.tracks().size(), 1u);
    EXPECT_EQ(tr.tracks()[0].status, TrackStatus::Tentative);
    EXPECT_TRUE(displayed(tr).empty());
}

TEST(Tracker, ConfirmsAfterThreeAssociatedPlots) {
    const Tracker two = trackStraightLine(2, {20'000, 0}, {-200, 0});
    EXPECT_TRUE(displayed(two).empty());

    const Tracker three = trackStraightLine(3, {20'000, 0}, {-200, 0});
    const auto d = displayed(three);
    ASSERT_EQ(d.size(), 1u);
    EXPECT_EQ(d[0]->status, TrackStatus::Confirmed);
    EXPECT_EQ(d[0]->trackNumber, 1);
}

TEST(Tracker, EstimatesConstantVelocity) {
    const Vec2 v{150.0, -80.0};
    const Tracker tr = trackStraightLine(10, {-30'000, 40'000}, v);
    const auto d = displayed(tr);
    ASSERT_EQ(d.size(), 1u);
    EXPECT_NEAR(d[0]->velocity.x, v.x, 1.0);
    EXPECT_NEAR(d[0]->velocity.y, v.y, 1.0);
    EXPECT_NEAR(d[0]->speed(), v.norm(), 1.0);
}

TEST(Tracker, OnlyOnePlotPerTrackPerScan) {
    Tracker tr;
    tr.process(sweepWith(0.0, {plotAt(0.0, {0, 50'000})}));
    // A second nearby plot half a second later must start a new track
    // rather than update the first one.
    tr.process(sweepWith(0.5, {plotAt(0.5, {50, 50'000})}));
    EXPECT_EQ(tr.tracks().size(), 2u);
}

TEST(Tracker, CoastsThenDropsWhenPlotsStop) {
    Tracker tr = trackStraightLine(5, {0, 30'000}, {0, -100});
    ASSERT_EQ(displayed(tr).size(), 1u);
    const double last = 4 * kScan;

    tr.process(sweepWith(last + 2.0 * kScan, {}));
    ASSERT_EQ(displayed(tr).size(), 1u);
    EXPECT_EQ(displayed(tr)[0]->status, TrackStatus::Coasting);

    tr.process(sweepWith(last + 5.0 * kScan, {}));
    EXPECT_TRUE(tr.tracks().empty());
}

TEST(Tracker, CoastingTrackRecoversOnNewPlot) {
    const Vec2 start{0, 30'000};
    const Vec2 v{0, -100};
    Tracker tr = trackStraightLine(5, start, v);
    // Miss two scans, then detect again where the target really is.
    const double t = 7 * kScan;
    tr.process(sweepWith(t - kScan, {}));
    ASSERT_EQ(displayed(tr)[0]->status, TrackStatus::Coasting);
    tr.process(sweepWith(t, {plotAt(t, start + v * t)}));
    ASSERT_EQ(displayed(tr).size(), 1u);
    EXPECT_EQ(displayed(tr)[0]->status, TrackStatus::Confirmed);
    EXPECT_EQ(displayed(tr)[0]->trackNumber, 1);
}

TEST(Tracker, TwoSeparatedTargetsKeepSeparateTracks) {
    Tracker tr;
    for (int k = 0; k < 6; ++k) {
        const double t = k * kScan;
        tr.process(sweepWith(t, {plotAt(t, Vec2{-20'000, 10'000} + Vec2{200, 0} * t),
                                 plotAt(t, Vec2{20'000, -10'000} + Vec2{-200, 0} * t)}));
    }
    const auto d = displayed(tr);
    ASSERT_EQ(d.size(), 2u);
    EXPECT_NE(d[0]->trackNumber, d[1]->trackNumber);
}

TEST(Tracker, IdentityFromIffAndOperatorOverride) {
    Tracker tr;
    IffReply civil;
    civil.mode3a = 2341;
    civil.altitude_ft = 35'000;
    for (int k = 0; k < 3; ++k) {
        const double t = k * kScan;
        Plot p = plotAt(t, Vec2{0, 50'000} + Vec2{0, -200} * t);
        p.iff = civil;
        tr.process(sweepWith(t, {p}));
    }
    const Track* track = tr.findByTrackNumber(1);
    ASSERT_NE(track, nullptr);
    EXPECT_EQ(track->identity, Identity::Neutral);
    EXPECT_EQ(track->squawk.value_or(0), 2341);
    EXPECT_DOUBLE_EQ(track->altitude_ft.value_or(0), 35'000);

    ASSERT_TRUE(tr.setManualIdentity(1, Identity::Hostile));
    EXPECT_EQ(tr.findByTrackNumber(1)->identity, Identity::Hostile);
    EXPECT_TRUE(tr.findByTrackNumber(1)->identityManual);

    ASSERT_TRUE(tr.setManualIdentity(1, std::nullopt));
    EXPECT_EQ(tr.findByTrackNumber(1)->identity, Identity::Neutral);
    EXPECT_FALSE(tr.setManualIdentity(999, Identity::Friend));
}

TEST(Tracker, EmergencySquawkIsFlagged) {
    Track t;
    t.squawk = 7700;
    EXPECT_TRUE(t.isEmergency());
    t.squawk = 7000;
    EXPECT_FALSE(t.isEmergency());
}

// End-to-end: simulator -> tracker. Every strong, IFF-equipped target in
// the default scenario that has been in coverage for a while should be
// held by a confirmed track within a few hundred metres.
TEST(TrackerIntegration, TracksDefaultScenarioTargets) {
    Simulator sim(RadarParams{}, defaultScenario(), 2026);
    Tracker tr;
    for (int i = 0; i < 60 * 20; ++i) {  // one simulated minute at 20 Hz
        tr.process(sim.advance(0.05));
    }

    int held = 0;
    int considered = 0;
    for (const auto& truth : sim.groundTruth()) {
        const double range = truth.position.norm();
        const RadarParams radar;
        const double horizon =
            radarHorizon_m(radar.antennaHeight_m, truth.altitude_ft * 0.3048);
        if (range < 5'000 || range > 120'000 || range > horizon) {
            continue;  // not observable, so not expected to be tracked
        }
        ++considered;
        for (const auto& t : tr.tracks()) {
            if (t.isDisplayed() && (t.position - truth.position).norm() < 1'500) {
                ++held;
                break;
            }
        }
    }
    ASSERT_GT(considered, 3);
    // The small drone may legitimately be lost; everything else is held.
    EXPECT_GE(held, considered - 1);
}

TEST(Tracker, ClutterZoneNeedsMoreHitsToConfirm) {
    // 5 km from the radar: inside the default 10 km clutter zone.
    const Tracker four = trackStraightLine(4, {0, 5'000}, {0, 50});
    EXPECT_TRUE(displayed(four).empty());
    const Tracker five = trackStraightLine(5, {0, 5'000}, {0, 50});
    EXPECT_EQ(displayed(five).size(), 1u);
}

TEST(Tracker, FollowsHardTurnWithoutTrackBreak) {
    // 290 m/s, 3 deg/s turn (about 1.5 g) after a straight leg, with one
    // missed scan in the middle of the turn - as when the target crosses
    // the MTI notch.
    Tracker tr;
    Vec2 pos{0, 60'000};
    double heading = 180.0;
    const double speed = 290.0;
    int trackNumber = 0;
    for (int k = 0; k < 30; ++k) {
        const double t = k * kScan;
        if (k != 15) {
            tr.process(sweepWith(t, {plotAt(t, pos)}));
        }
        if (k >= 3) {
            const auto d = displayed(tr);
            ASSERT_EQ(d.size(), 1u) << "scan " << k;
            if (trackNumber == 0) {
                trackNumber = d[0]->trackNumber;
            }
            EXPECT_EQ(d[0]->trackNumber, trackNumber) << "track broke at scan " << k;
        }
        // Advance the true target over one scan in small steps.
        for (int s = 0; s < 40; ++s) {
            if (k >= 8) {
                heading += 3.0 * kScan / 40.0;
            }
            pos += toCartesian({speed * kScan / 40.0, heading});
        }
    }
}
