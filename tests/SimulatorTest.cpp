#include <gtest/gtest.h>

#include "core/Simulator.h"

using namespace radar;

namespace {

Scenario singleTarget(TargetSpec spec) {
    Scenario s;
    s.targets.push_back(spec);
    s.minimumTraffic = 0;
    return s;
}

RadarParams noClutter() {
    RadarParams p;
    p.falseAlarmsPerScan = 0.0;
    return p;
}

}  // namespace

TEST(Simulator, DetectionProbabilityFallsWithRangeAndRisesWithRcs) {
    const RadarParams p;
    EXPECT_GT(detectionProbability(p, 20'000, 1.0), detectionProbability(p, 120'000, 1.0));
    EXPECT_GT(detectionProbability(p, 80'000, 10.0), detectionProbability(p, 80'000, 0.1));
    EXPECT_GT(detectionProbability(p, 50'000, 30.0), 0.99);
    EXPECT_LT(detectionProbability(p, 140'000, 0.01), 0.01);
}

TEST(Simulator, AntennaCompletesOneRotationPerPeriod) {
    Simulator sim(noClutter(), singleTarget({}), 1);
    const double T = sim.info().rotationPeriod_s;
    double swept = 0.0;
    for (int i = 0; i < 80; ++i) {
        swept += sim.advance(T / 80.0).sweep_deg;
    }
    EXPECT_NEAR(swept, 360.0, 1e-9);
    // Accumulated rounding may land on 359.999..., so compare across the wrap.
    EXPECT_NEAR(bearingDifference(sim.antennaBearing(), 0.0), 0.0, 1e-6);
    EXPECT_NEAR(sim.currentTime(), T, 1e-9);
}

TEST(Simulator, StrongTargetIsDetectedOncePerScanNearTruth) {
    TargetSpec t;
    t.start = {40'000.0, 45.0};
    t.rcs_m2 = 50.0;
    Simulator sim(noClutter(), singleTarget(t), 7);

    int plots = 0;
    const int scans = 10;
    for (int i = 0; i < scans * 80; ++i) {
        const SweepData s = sim.advance(sim.info().rotationPeriod_s / 80.0);
        for (const Plot& p : s.plots) {
            ++plots;
            EXPECT_NEAR(p.polar.range_m, 40'000.0, 300.0);
            EXPECT_NEAR(p.polar.bearing_deg, 45.0, 1.0);
        }
    }
    EXPECT_EQ(plots, scans);
}

TEST(Simulator, IffReplyCarriesSquawkAndRoundedAltitude) {
    TargetSpec t;
    t.start = {30'000.0, 10.0};
    t.rcs_m2 = 50.0;
    t.altitude_ft = 12'345.0;
    t.squawk = 7700;
    RadarParams p = noClutter();
    p.iffReplyProbability = 1.0;
    Simulator sim(p, singleTarget(t), 3);

    bool sawReply = false;
    for (int i = 0; i < 80; ++i) {
        for (const Plot& plot : sim.advance(0.05).plots) {
            ASSERT_TRUE(plot.iff.has_value());
            EXPECT_EQ(plot.iff->mode3a.value_or(0), 7700);
            EXPECT_DOUBLE_EQ(plot.iff->altitude_ft.value_or(0.0), 12'300.0);
            EXPECT_FALSE(plot.iff->mode5Valid);
            sawReply = true;
        }
    }
    EXPECT_TRUE(sawReply);
}

TEST(Simulator, SilentTargetNeverReplies) {
    TargetSpec t;
    t.start = {30'000.0, 10.0};
    t.rcs_m2 = 50.0;
    Simulator sim(noClutter(), singleTarget(t), 3);
    for (int i = 0; i < 400; ++i) {
        for (const Plot& plot : sim.advance(0.05).plots) {
            EXPECT_FALSE(plot.iff.has_value());
        }
    }
}

TEST(Simulator, SameSeedGivesIdenticalOutput) {
    Simulator a(RadarParams{}, defaultScenario(), 42);
    Simulator b(RadarParams{}, defaultScenario(), 42);
    for (int i = 0; i < 2000; ++i) {
        const SweepData sa = a.advance(0.05);
        const SweepData sb = b.advance(0.05);
        ASSERT_EQ(sa.plots.size(), sb.plots.size());
        for (std::size_t k = 0; k < sa.plots.size(); ++k) {
            EXPECT_DOUBLE_EQ(sa.plots[k].polar.range_m, sb.plots[k].polar.range_m);
        }
    }
}

TEST(Simulator, KeepsMinimumTrafficAirborne) {
    Scenario s;
    s.minimumTraffic = 9;
    Simulator sim(RadarParams{}, s, 11);
    for (int i = 0; i < 20 * 60 * 20; ++i) {  // 20 simulated minutes
        sim.advance(0.05);
    }
    EXPECT_GE(sim.groundTruth().size(), 9u);
}
