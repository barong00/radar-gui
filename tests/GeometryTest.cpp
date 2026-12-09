#include <gtest/gtest.h>

#include "core/Geometry.h"
#include "core/Units.h"

using namespace radar;

TEST(Geometry, NormalizeBearingWrapsIntoRange) {
    EXPECT_DOUBLE_EQ(normalizeBearing(0.0), 0.0);
    EXPECT_DOUBLE_EQ(normalizeBearing(360.0), 0.0);
    EXPECT_DOUBLE_EQ(normalizeBearing(370.0), 10.0);
    EXPECT_DOUBLE_EQ(normalizeBearing(-10.0), 350.0);
    EXPECT_DOUBLE_EQ(normalizeBearing(-720.0), 0.0);
    EXPECT_LT(normalizeBearing(-1e-15), 360.0);
}

TEST(Geometry, BearingDifferenceIsShortestSigned) {
    EXPECT_DOUBLE_EQ(bearingDifference(10.0, 350.0), 20.0);
    EXPECT_DOUBLE_EQ(bearingDifference(350.0, 10.0), -20.0);
    EXPECT_DOUBLE_EQ(bearingDifference(180.0, 0.0), 180.0);
}

TEST(Geometry, CompassConventionNorthIsPositiveY) {
    const Vec2 north = toCartesian({1000.0, 0.0});
    EXPECT_NEAR(north.x, 0.0, 1e-9);
    EXPECT_NEAR(north.y, 1000.0, 1e-9);

    const Vec2 east = toCartesian({1000.0, 90.0});
    EXPECT_NEAR(east.x, 1000.0, 1e-9);
    EXPECT_NEAR(east.y, 0.0, 1e-9);
}

TEST(Geometry, PolarCartesianRoundTrip) {
    for (double b = 0.0; b < 360.0; b += 7.5) {
        const Polar p{12345.0, b};
        const Polar back = toPolar(toCartesian(p));
        EXPECT_NEAR(back.range_m, p.range_m, 1e-6);
        EXPECT_NEAR(bearingDifference(back.bearing_deg, p.bearing_deg), 0.0, 1e-9) << "b=" << b;
    }
}

TEST(Geometry, HeadingOfVelocity) {
    EXPECT_NEAR(headingOf({0.0, -5.0}), 180.0, 1e-9);
    EXPECT_NEAR(headingOf({-5.0, 0.0}), 270.0, 1e-9);
}

TEST(Geometry, SweepContainmentHandlesWrap) {
    EXPECT_TRUE(bearingInSweep(5.0, 350.0, 20.0));
    EXPECT_TRUE(bearingInSweep(355.0, 350.0, 20.0));
    EXPECT_FALSE(bearingInSweep(10.0, 350.0, 20.0));  // end exclusive
    EXPECT_TRUE(bearingInSweep(350.0, 350.0, 20.0));  // start inclusive
    EXPECT_FALSE(bearingInSweep(100.0, 350.0, 20.0));
    EXPECT_TRUE(bearingInSweep(123.0, 0.0, 360.0));
    EXPECT_FALSE(bearingInSweep(0.0, 0.0, 0.0));
}

TEST(Units, OperatorConversions) {
    EXPECT_DOUBLE_EQ(units::metresToNm(1852.0), 1.0);
    EXPECT_NEAR(units::mpsToKnots(units::knotsToMps(450.0)), 450.0, 1e-9);
    EXPECT_DOUBLE_EQ(units::feetToFlightLevel(35000.0), 350.0);
}
