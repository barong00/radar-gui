#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <vector>

#include "core/AlertMonitor.h"
#include "core/SystemMonitor.h"
#include "core/TrackClassifier.h"
#include "core/Tracker.h"

namespace radar {

enum class EventType : std::uint8_t {
    // Routine: only kept in the track's own record. Weak targets miss a scan
    // all the time, which would bury the events that matter.
    Update,  // one radar measurement
    TrackCoasting,
    TrackResumed,
    // Also listed as events of the whole scope.
    TrackStarted,
    TrackLost,
    IdentityChanged,
    SquawkChanged,
    AlertRaised,
    AlertAcknowledged,
    AlertCleared,
    RadarConfigured,
    Classified,  // the target's reported class changed
};

// One line of the log: what happened, and the state of the track at that
// moment. Entries about the radar itself have track number 0 and no track data.
struct LogEntry {
    std::uint64_t sequence{0};  // only ever increases
    double time_s{0.0};
    int trackNumber{0};
    EventType type{EventType::Update};
    std::optional<AlertType> alert;         // set for alert events about a track ...
    std::optional<SystemAlarm> system;      // ... or about the radar
    std::optional<RadarSettings> settings;  // set for RadarConfigured only
    std::optional<TargetClass> targetClass;  // set for Classified only
    double classConfidence{0.0};

    bool isAlert() const { return alert.has_value() || system.has_value(); }

    std::optional<Polar> position;  // empty if the track's record is already gone
    double speed_mps{0.0};
    double course_deg{0.0};
    std::optional<double> altitude_ft;
    std::optional<std::uint16_t> squawk;
    Identity identity{Identity::Unknown};
    bool identityManual{false};
    bool manoeuvring{false};
};

// Everything recorded about one track, kept for a while after it is lost.
struct TrackRecord {
    int internalId{0};
    bool lost{false};
    double firstSeen_s{0.0};       // when it was first displayed
    double closestRange_m{0.0};    // smallest range at a measurement so far ...
    double closest_s{0.0};         // ... and when
    int updates{0};                // measurements since it was first displayed
    std::deque<LogEntry> entries;  // measurements and events, oldest first

    // Last observed state, to detect what changed.
    LogEntry current;
    double lastUpdate_s{0.0};
    bool coasting{false};
};

// Keeps the history of the air picture: a list of events for the whole
// scope, and a detailed record for every track.
//
// It only observes. Events are found by comparing the tracks and alerts with
// the previous call, so the tracker and the alert rules do not know that a
// log exists. Every track is recorded from the start, not from the moment
// the operator selects it: the interesting part is often what came before.
//
// Memory is bounded; the oldest entries go first.
class EventLog {
public:
    static constexpr std::size_t kMaxEvents = 2000;
    static constexpr std::size_t kMaxEntriesPerTrack = 1800;  // about 2 h at 15 rpm
    static constexpr std::size_t kMaxLostTracks = 100;

    // Call after every change to the tracks or alerts.
    void observe(const std::vector<Track>& tracks, const std::vector<Alert>& alerts, double now_s);
    // Call when the classifier reports a different class for a track.
    void observeClassification(const Track& t, TargetClass targetClass, double confidence,
                               double now_s);

    // Call after every change to the radar's settings or alarms.
    void observeSystem(const RadarSettings& settings, const std::vector<SystemAlarm>& alarms,
                       double now_s);

    const std::deque<LogEntry>& events() const { return events_; }  // oldest first
    const TrackRecord* track(int trackNumber) const;

private:
    void observeTrack(const Track& t, double now_s);
    void observeLostTracks(const std::vector<Track>& tracks, double now_s);
    void observeAlerts(const std::vector<Alert>& alerts, double now_s);
    void addEvent(TrackRecord& record, EventType type, double now_s);
    void addSystemEvent(const SystemAlarm& alarm, EventType type, double now_s);
    void addAlertEvent(const Alert& alert, EventType type, double now_s);
    void append(std::deque<LogEntry>& list, LogEntry entry, std::size_t limit);

    std::uint64_t nextSequence_{1};
    std::deque<LogEntry> events_;
    std::map<int, TrackRecord> records_;  // by track number
    std::deque<int> lostTracks_;          // oldest loss first
    std::vector<Alert> previousAlerts_;
    std::vector<SystemAlarm> previousAlarms_;
    std::optional<RadarSettings> previousSettings_;
};

}  // namespace radar
