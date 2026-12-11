#include <gtest/gtest.h>

#include "core/AlertMonitor.h"

using namespace radar;

namespace {

Track confirmedTrack(int tn, Vec2 pos, Identity id) {
    Track t;
    t.trackNumber = tn;
    t.status = TrackStatus::Confirmed;
    t.position = pos;
    t.identity = id;
    return t;
}

}  // namespace

TEST(AlertMonitor, EmergencySquawkRaisesAlert) {
    Track t = confirmedTrack(7, {0, 100'000}, Identity::Neutral);
    t.squawk = 7700;
    AlertMonitor m;
    m.update({t}, 10.0);
    ASSERT_EQ(m.alerts().size(), 1u);
    EXPECT_EQ(m.alerts()[0].type, AlertType::Emergency);
    EXPECT_EQ(m.alerts()[0].trackNumber, 7);
    EXPECT_FALSE(m.alerts()[0].acknowledged);
}

TEST(AlertMonitor, OnlyUnfriendlyTracksViolateTheZone) {
    AlertMonitor m(20'000.0);
    m.update({confirmedTrack(1, {0, 10'000}, Identity::Unknown),
              confirmedTrack(2, {0, 10'000}, Identity::Hostile),
              confirmedTrack(3, {0, 10'000}, Identity::Friend),
              confirmedTrack(4, {0, 10'000}, Identity::Neutral),
              confirmedTrack(5, {0, 30'000}, Identity::Unknown)},
             0.0);
    EXPECT_TRUE(m.hasAlert(1));
    EXPECT_TRUE(m.hasAlert(2));
    EXPECT_FALSE(m.hasAlert(3));
    EXPECT_FALSE(m.hasAlert(4));
    EXPECT_FALSE(m.hasAlert(5));
}

TEST(AlertMonitor, TentativeTracksNeverAlert) {
    Track t = confirmedTrack(0, {0, 1'000}, Identity::Unknown);
    t.status = TrackStatus::Tentative;
    AlertMonitor m;
    m.update({t}, 0.0);
    EXPECT_TRUE(m.alerts().empty());
}

TEST(AlertMonitor, AcknowledgementSurvivesUpdatesButNotReRaise) {
    AlertMonitor m(20'000.0);
    const Track inside = confirmedTrack(3, {0, 10'000}, Identity::Unknown);
    const Track outside = confirmedTrack(3, {0, 30'000}, Identity::Unknown);

    m.update({inside}, 0.0);
    EXPECT_EQ(m.unacknowledgedCount(), 1);
    EXPECT_TRUE(m.acknowledge(3));
    EXPECT_EQ(m.unacknowledgedCount(), 0);

    m.update({inside}, 4.0);  // still inside: stays acknowledged
    EXPECT_TRUE(m.hasAlert(3));
    EXPECT_FALSE(m.hasUnacknowledged(3));
    EXPECT_DOUBLE_EQ(m.alerts()[0].raised_s, 0.0);

    m.update({outside}, 8.0);  // condition cleared
    EXPECT_FALSE(m.hasAlert(3));

    m.update({inside}, 12.0);  // comes back: a new, unacknowledged alert
    EXPECT_TRUE(m.hasUnacknowledged(3));
}

TEST(AlertMonitor, AcknowledgedAlertClearsWhenTrackIsDropped) {
    AlertMonitor m(20'000.0);
    m.update({confirmedTrack(9, {0, 5'000}, Identity::Hostile)}, 0.0);
    EXPECT_TRUE(m.acknowledge(9));
    m.update({}, 4.0);
    EXPECT_TRUE(m.alerts().empty());
}

TEST(AlertMonitor, UnacknowledgedAlertOutlivesDroppedTrack) {
    Track t = confirmedTrack(9, {0, 50'000}, Identity::Neutral);
    t.squawk = std::uint16_t{7700};
    AlertMonitor m(20'000.0);
    m.update({t}, 0.0);
    m.update({}, 20.0);
    m.update({}, 24.0);
    ASSERT_EQ(m.alerts().size(), 1u);
    EXPECT_TRUE(m.alerts()[0].trackLost);
    EXPECT_EQ(m.alerts()[0].squawk.value_or(0), 7700);  // still describable
    EXPECT_DOUBLE_EQ(m.alerts()[0].raised_s, 0.0);

    // Gone at once, even if no further update comes (frozen display).
    m.acknowledgeAll();
    EXPECT_TRUE(m.alerts().empty());
}

TEST(AlertMonitor, ChangedEmergencyCodeRaisesNewAlert) {
    Track t = confirmedTrack(5, {0, 50'000}, Identity::Neutral);
    t.squawk = std::uint16_t{7600};
    AlertMonitor m(20'000.0);
    m.update({t}, 0.0);
    EXPECT_TRUE(m.acknowledge(5));

    t.squawk = std::uint16_t{7700};
    m.update({t}, 4.0);
    ASSERT_EQ(m.alerts().size(), 1u);  // replaces the 7600 alert
    EXPECT_TRUE(m.hasUnacknowledged(5));
    EXPECT_DOUBLE_EQ(m.alerts()[0].raised_s, 4.0);
}

TEST(AlertMonitor, SquawkChangeDoesNotReRaiseZoneViolation) {
    Track t = confirmedTrack(6, {0, 5'000}, Identity::Hostile);
    t.squawk = std::uint16_t{1234};
    AlertMonitor m(20'000.0);
    m.update({t}, 0.0);
    EXPECT_TRUE(m.acknowledge(6));
    t.squawk = std::uint16_t{4321};
    m.update({t}, 4.0);
    EXPECT_TRUE(m.hasAlert(6));
    EXPECT_FALSE(m.hasUnacknowledged(6));
}

TEST(AlertMonitor, AcknowledgeAllAndUnknownTrack) {
    Track e = confirmedTrack(1, {0, 50'000}, Identity::Neutral);
    e.squawk = 7600;
    AlertMonitor m(20'000.0);
    m.update({e, confirmedTrack(2, {0, 5'000}, Identity::Unknown)}, 0.0);
    EXPECT_EQ(m.unacknowledgedCount(), 2);
    EXPECT_FALSE(m.acknowledge(99));
    m.acknowledgeAll();
    EXPECT_EQ(m.unacknowledgedCount(), 0);
}

TEST(AlertMonitor, ZoneCheckUsesExtrapolatedPosition) {
    // Last plot outside the zone, but flying inbound fast enough that by
    // "now" the extrapolated position is inside.
    Track t = confirmedTrack(4, {0, 21'000}, Identity::Unknown);
    t.velocity = {0, -300};
    t.lastUpdate_s = 0.0;
    AlertMonitor m(20'000.0);
    m.update({t}, 1.0);
    EXPECT_FALSE(m.hasAlert(4));
    m.update({t}, 4.0);
    EXPECT_TRUE(m.hasAlert(4));
}
