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

// An idealised radar: no clutter, no horizon, no MTI notch. Lets each test
// switch on exactly the effect it is about.
RadarParams noClutter() {
    RadarParams p;
    p.falseAlarmsPerScan = 0.0;
    p.groundClutterPerScan = 0.0;
    p.earthCurvature = false;
    p.mtiNotchPdFactor = 1.0;
    return p;
}

int countPlots(Simulator& sim, int scans) {
    int n = 0;
    const int steps = scans * 80;
    for (int i = 0; i < steps; ++i) {
        n += static_cast<int>(sim.advance(sim.status().settings.rotationPeriod_s / 80.0).plots.size());
    }
    return n;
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
    const double T = sim.status().settings.rotationPeriod_s;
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
        const SweepData s = sim.advance(sim.status().settings.rotationPeriod_s / 80.0);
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

TEST(RadarPhysics, HorizonFollowsFourThirdsEarthModel) {
    EXPECT_NEAR(radarHorizon_m(15.0, 0.0), 15'960.0, 50.0);
    EXPECT_NEAR(radarHorizon_m(15.0, 300 * 0.3048), 55'350.0, 100.0);  // 300 ft
    EXPECT_GT(radarHorizon_m(15.0, 10'000.0), radarHorizon_m(15.0, 1'000.0));
}

TEST(RadarPhysics, RadialSpeedSign) {
    EXPECT_NEAR(radialSpeed({0, 10'000}, {0, 100}), 100.0, 1e-9);   // receding
    EXPECT_NEAR(radialSpeed({0, 10'000}, {0, -100}), -100.0, 1e-9); // approaching
    EXPECT_NEAR(radialSpeed({0, 10'000}, {100, 0}), 0.0, 1e-9);     // tangential
}

TEST(RadarPhysics, LowTargetIsHiddenBeyondHorizon) {
    RadarParams p = noClutter();
    p.earthCurvature = true;

    TargetSpec low;
    low.start = {80'000.0, 30.0};
    low.heading_deg = 30.0;  // slowly receding, well outside the MTI notch
    low.speed_mps = 50.0;
    low.altitude_ft = 300.0;  // horizon ~55 km
    low.rcs_m2 = 50.0;
    low.squawk = 1234;
    Simulator far(p, singleTarget(low), 5);
    EXPECT_EQ(countPlots(far, 5), 0);

    low.start = {30'000.0, 30.0};
    Simulator near(p, singleTarget(low), 5);
    EXPECT_GE(countPlots(near, 5), 4);
}

TEST(RadarPhysics, TangentialTargetFallsIntoMtiNotch) {
    RadarParams p = noClutter();
    p.mtiNotchPdFactor = 0.1;

    // Orbit centred on the radar: always flying across the line of sight.
    TargetSpec orbit;
    orbit.start = {40'000.0, 0.0};
    orbit.heading_deg = 90.0;
    orbit.speed_mps = 200.0;
    orbit.turnRate_dps = 200.0 / 40'000.0 * 180.0 / 3.14159265358979;
    orbit.altitude_ft = 20'000.0;
    orbit.rcs_m2 = 50.0;
    Simulator tangential(p, singleTarget(orbit), 9);

    TargetSpec inbound = orbit;
    inbound.heading_deg = 180.0;
    inbound.turnRate_dps = 0.0;
    Simulator radial(p, singleTarget(inbound), 9);

    const int scans = 30;
    EXPECT_LE(countPlots(tangential, scans), 9);
    EXPECT_GE(countPlots(radial, scans), scans - 1);
}

TEST(RadarPhysics, GroundClutterStaysNearTheRadar) {
    RadarParams p = noClutter();
    p.groundClutterPerScan = 50.0;
    Scenario empty;
    empty.minimumTraffic = 0;
    Simulator sim(p, empty, 13);
    int n = 0;
    for (int i = 0; i < 400; ++i) {
        for (const Plot& plot : sim.advance(0.05).plots) {
            ++n;
            EXPECT_LE(plot.polar.range_m, p.groundClutterRange_m);
        }
    }
    EXPECT_GT(n, 100);
}
