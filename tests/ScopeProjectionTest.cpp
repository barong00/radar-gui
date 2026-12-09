#include <gtest/gtest.h>

#include "app/ScopeProjection.h"

using radar::Vec2;

namespace {
// 800 x 600 widget, 40 px margin -> scope radius 260 px, 100 km range.
ScopeProjection makeProjection() { return ScopeProjection(QSizeF(800, 600), 100'000.0, 40.0); }
}  // namespace

TEST(ScopeProjection, RadarIsAtWidgetCentre) {
    const ScopeProjection p = makeProjection();
    EXPECT_DOUBLE_EQ(p.radiusPx(), 260.0);
    const QPointF c = p.toScreen({0, 0});
    EXPECT_DOUBLE_EQ(c.x(), 400.0);
    EXPECT_DOUBLE_EQ(c.y(), 300.0);
}

TEST(ScopeProjection, NorthIsUpAndEastIsRight) {
    const ScopeProjection p = makeProjection();
    const QPointF north = p.toScreen({0, 100'000});
    EXPECT_DOUBLE_EQ(north.x(), 400.0);
    EXPECT_DOUBLE_EQ(north.y(), 40.0);  // top edge of the scope
    const QPointF east = p.toScreen({100'000, 0});
    EXPECT_DOUBLE_EQ(east.x(), 660.0);
    EXPECT_DOUBLE_EQ(east.y(), 300.0);
}

TEST(ScopeProjection, ScreenWorldRoundTrip) {
    const ScopeProjection p = makeProjection();
    for (const Vec2 w : {Vec2{12'345, -6'789}, Vec2{-50'000, 50'000}, Vec2{0, 0}}) {
        const Vec2 back = p.toWorld(p.toScreen(w));
        EXPECT_NEAR(back.x, w.x, 1e-6);
        EXPECT_NEAR(back.y, w.y, 1e-6);
    }
}

TEST(ScopeProjection, BearingDirectionMatchesCompass) {
    const QPointF e = ScopeProjection::direction(90.0);
    EXPECT_NEAR(e.x(), 1.0, 1e-12);
    EXPECT_NEAR(e.y(), 0.0, 1e-12);
    const QPointF s = ScopeProjection::direction(180.0);
    EXPECT_NEAR(s.x(), 0.0, 1e-12);
    EXPECT_NEAR(s.y(), 1.0, 1e-12);  // south is down on screen
}

TEST(ScopeProjection, ScopeUsesTheShorterSide) {
    const ScopeProjection tall(QSizeF(300, 1000), 1'000.0, 0.0);
    EXPECT_DOUBLE_EQ(tall.radiusPx(), 150.0);
    const ScopeProjection tiny(QSizeF(10, 10), 1'000.0, 40.0);
    EXPECT_DOUBLE_EQ(tiny.radiusPx(), 10.0);  // never collapses to zero or negative
}
