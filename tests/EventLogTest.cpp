#include <gtest/gtest.h>

#include "core/EventLog.h"

using namespace radar;

namespace {

Track displayedTrack(int tn, Vec2 pos, Identity id = Identity::Neutral) {
    Track t;
    t.internalId = 100 + tn;
    t.trackNumber = tn;
    t.status = TrackStatus::Confirmed;
    t.position = pos;
    t.identity = id;
    return t;
}

// Tracks, alerts and log wired together as in RadarEngine.
struct Picture {
    std::vector<Track> tracks;
    AlertMonitor alerts{20'000.0};
    EventLog log;

    void observe(double now_s) {
        alerts.update(tracks, now_s);
        log.observe(tracks, alerts.alerts(), now_s);
    }
    void acknowledgeAll(double now_s) {
        alerts.acknowledgeAll();
        log.observe(tracks, alerts.alerts(), now_s);
    }
    std::vector<EventType> types() const {
        std::vector<EventType> result;
        for (const LogEntry& e : log.events()) {
            result.push_back(e.type);
        }
        return result;
    }
};

using Types = std::vector<EventType>;

}  // namespace

TEST(EventLog, TentativeTracksAreNotLogged) {
    Picture p;
    p.tracks = {displayedTrack(0, {0, 50'000})};
    p.tracks[0].status = TrackStatus::Tentative;
    p.observe(1.0);
    EXPECT_TRUE(p.log.events().empty());
}

TEST(EventLog, LogsTheLifeOfATrackOnceEach) {
    Picture p;
    p.tracks = {displayedTrack(1, {0, 50'000})};
    p.observe(1.0);
    p.observe(2.0);  // nothing changed
    p.tracks[0].status = TrackStatus::Coasting;
    p.observe(8.0);
    p.observe(9.0);
    p.tracks[0].status = TrackStatus::Confirmed;
    p.observe(12.0);
    p.tracks.clear();
    p.observe(30.0);
    p.observe(31.0);
    // Coasting is routine: in the track's record, not in the event list.
    EXPECT_EQ(p.types(), (Types{EventType::TrackStarted, EventType::TrackLost}));
    Types record;
    for (const LogEntry& e : p.log.track(1)->entries) {
        record.push_back(e.type);
    }
    EXPECT_EQ(record, (Types{EventType::Update, EventType::TrackStarted, EventType::TrackCoasting,
                             EventType::TrackResumed, EventType::TrackLost}));
    EXPECT_DOUBLE_EQ(p.log.events().back().time_s, 30.0);
}

TEST(EventLog, LogsIdentityAndSquawkChanges) {
    Picture p;
    p.tracks = {displayedTrack(1, {0, 50'000})};
    p.observe(1.0);
    p.tracks[0].identity = Identity::Hostile;
    p.tracks[0].identityManual = true;
    p.observe(2.0);
    p.tracks[0].squawk = std::uint16_t{1234};
    p.observe(3.0);
    ASSERT_EQ(p.types(), (Types{EventType::TrackStarted, EventType::IdentityChanged,
                                EventType::SquawkChanged}));
    EXPECT_EQ(p.log.events()[1].identity, Identity::Hostile);
    EXPECT_TRUE(p.log.events()[1].identityManual);
    EXPECT_EQ(p.log.events()[2].squawk, std::uint16_t{1234});
}

TEST(EventLog, LogsAlertLifeCycle) {
    Picture p;
    p.tracks = {displayedTrack(1, {0, 10'000}, Identity::Unknown)};
    p.observe(1.0);
    p.acknowledgeAll(2.0);
    p.tracks[0].position = {0, 30'000};
    p.observe(3.0);
    EXPECT_EQ(p.types(), (Types{EventType::TrackStarted, EventType::AlertRaised,
                                EventType::AlertAcknowledged, EventType::AlertCleared}));
}

TEST(EventLog, AcknowledgingTheAlertOfALostTrackIsNotLoggedAsCleared) {
    Picture p;
    p.tracks = {displayedTrack(1, {0, 10'000}, Identity::Unknown)};
    p.observe(1.0);
    p.tracks.clear();
    p.observe(20.0);
    p.acknowledgeAll(25.0);
    EXPECT_EQ(p.types(), (Types{EventType::TrackStarted, EventType::AlertRaised,
                                EventType::TrackLost, EventType::AlertAcknowledged}));
}

TEST(EventLog, ChangedEmergencyCodeLogsBothCodes) {
    Picture p;
    p.tracks = {displayedTrack(1, {0, 50'000})};
    p.tracks[0].squawk = std::uint16_t{7600};
    p.observe(1.0);
    p.tracks[0].squawk = std::uint16_t{7700};
    p.observe(5.0);
    ASSERT_EQ(p.types(), (Types{EventType::TrackStarted, EventType::AlertRaised,
                                EventType::SquawkChanged, EventType::AlertCleared,
                                EventType::AlertRaised}));
    EXPECT_EQ(p.log.events()[3].squawk, std::uint16_t{7600});
    EXPECT_EQ(p.log.events()[4].squawk, std::uint16_t{7700});
}

TEST(EventLog, TrackRecordHasOneUpdatePerMeasurement) {
    Picture p;
    p.tracks = {displayedTrack(1, {0, 50'000}), displayedTrack(2, {0, 90'000})};
    for (double now : {0.0, 0.05, 4.0, 4.05, 8.0}) {
        if (now == 4.0 || now == 8.0) {
            p.tracks[0].lastUpdate_s = now;
            p.tracks[0].position = {0, now == 4.0 ? 40'000.0 : 45'000.0};
        }
        p.observe(now);
    }
    const TrackRecord* r = p.log.track(1);
    ASSERT_NE(r, nullptr);
    EXPECT_EQ(r->updates, 3);
    EXPECT_EQ(r->entries.size(), 4u);  // 3 measurements and "new track"
    EXPECT_DOUBLE_EQ(r->closestRange_m, 40'000.0);
    EXPECT_DOUBLE_EQ(r->closest_s, 4.0);
    for (const LogEntry& e : r->entries) {
        EXPECT_EQ(e.trackNumber, 1);
    }
}

TEST(EventLog, RecordSurvivesTheTrackButNotReuseOfItsNumber) {
    Picture p;
    p.tracks = {displayedTrack(1, {0, 50'000})};
    p.observe(1.0);
    p.tracks.clear();
    p.observe(20.0);
    ASSERT_NE(p.log.track(1), nullptr);
    EXPECT_TRUE(p.log.track(1)->lost);

    p.tracks = {displayedTrack(1, {0, 70'000})};
    p.tracks[0].internalId = 999;
    p.observe(50.0);
    EXPECT_FALSE(p.log.track(1)->lost);
    EXPECT_EQ(p.log.track(1)->updates, 1);
    EXPECT_DOUBLE_EQ(p.log.track(1)->firstSeen_s, 50.0);
}

TEST(EventLog, MemoryIsBounded) {
    Picture p;
    const int count = static_cast<int>(EventLog::kMaxEvents);
    for (int tn = 1; tn <= count; ++tn) {  // two events each: started, lost
        p.tracks = {displayedTrack(tn, {0, 50'000})};
        p.observe(tn);
    }
    EXPECT_EQ(p.log.events().size(), EventLog::kMaxEvents);
    EXPECT_EQ(p.log.track(1), nullptr);
    EXPECT_NE(p.log.track(count - 1), nullptr);

    for (std::size_t i = 0; i < EventLog::kMaxEntriesPerTrack + 10; ++i) {
        p.tracks[0].lastUpdate_s = 5000.0 + static_cast<double>(i);
        p.observe(p.tracks[0].lastUpdate_s);
    }
    EXPECT_EQ(p.log.track(count)->entries.size(), EventLog::kMaxEntriesPerTrack);
}
