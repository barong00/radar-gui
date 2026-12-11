#include "core/EventLog.h"

#include <algorithm>
#include <utility>

namespace radar {

namespace {

LogEntry snapshot(const Track& t, double time_s) {
    LogEntry e;
    e.time_s = time_s;
    e.trackNumber = t.trackNumber;
    e.position = toPolar(t.predict(time_s));
    e.speed_mps = t.speed();
    e.course_deg = t.heading();
    e.altitude_ft = t.altitude_ft;
    e.squawk = t.squawk;
    e.identity = t.identity;
    e.identityManual = t.identityManual;
    e.manoeuvring = t.isManoeuvring();
    return e;
}

const Alert* findAlert(const std::vector<Alert>& alerts, const Alert& wanted) {
    const auto it = std::find_if(alerts.begin(), alerts.end(), [&](const Alert& a) {
        return a.trackNumber == wanted.trackNumber && a.type == wanted.type &&
               a.raised_s == wanted.raised_s &&
               (a.type != AlertType::Emergency || a.squawk == wanted.squawk);
    });
    return it == alerts.end() ? nullptr : &*it;
}

}  // namespace

const TrackRecord* EventLog::track(int trackNumber) const {
    const auto it = records_.find(trackNumber);
    return it == records_.end() ? nullptr : &it->second;
}

void EventLog::observe(const std::vector<Track>& tracks, const std::vector<Alert>& alerts,
                       double now_s) {
    observeLostTracks(tracks, now_s);
    for (const Track& t : tracks) {
        if (t.isDisplayed()) {
            observeTrack(t, now_s);
        }
    }
    observeAlerts(alerts, now_s);
}

void EventLog::observeTrack(const Track& t, double now_s) {
    const bool coasting = t.status == TrackStatus::Coasting;
    const auto known = records_.find(t.trackNumber);
    const bool isNew = known == records_.end() || known->second.internalId != t.internalId;

    TrackRecord& record = records_[t.trackNumber];
    if (isNew) {
        // Track numbers are reused after 9999: never continue an old record.
        lostTracks_.erase(std::remove(lostTracks_.begin(), lostTracks_.end(), t.trackNumber),
                          lostTracks_.end());
        record = TrackRecord{};
        record.internalId = t.internalId;
        record.firstSeen_s = now_s;
    }
    const LogEntry before = std::exchange(record.current, snapshot(t, now_s));

    if (isNew || t.lastUpdate_s != record.lastUpdate_s) {
        const double range_m = t.position.norm();
        if (record.updates == 0 || range_m < record.closestRange_m) {
            record.closestRange_m = range_m;
            record.closest_s = t.lastUpdate_s;
        }
        ++record.updates;
        record.lastUpdate_s = t.lastUpdate_s;
        append(record.entries, snapshot(t, t.lastUpdate_s), kMaxEntriesPerTrack);
    }

    if (isNew) {
        addEvent(record, EventType::TrackStarted, now_s);
    } else {
        if (coasting != record.coasting) {
            addEvent(record, coasting ? EventType::TrackCoasting : EventType::TrackResumed, now_s);
        }
        if (t.squawk != before.squawk) {
            addEvent(record, EventType::SquawkChanged, now_s);
        }
        if (t.identity != before.identity || t.identityManual != before.identityManual) {
            addEvent(record, EventType::IdentityChanged, now_s);
        }
    }
    record.coasting = coasting;
}

void EventLog::observeLostTracks(const std::vector<Track>& tracks, double now_s) {
    for (auto& item : records_) {
        TrackRecord& record = item.second;
        const bool exists = std::any_of(tracks.begin(), tracks.end(), [&](const Track& t) {
            return t.trackNumber == item.first && t.internalId == record.internalId;
        });
        if (!record.lost && !exists) {
            record.lost = true;
            lostTracks_.push_back(item.first);
            addEvent(record, EventType::TrackLost, now_s);
        }
    }
    while (lostTracks_.size() > kMaxLostTracks) {
        records_.erase(lostTracks_.front());
        lostTracks_.pop_front();
    }
}

void EventLog::observeAlerts(const std::vector<Alert>& alerts, double now_s) {
    for (const Alert& old : previousAlerts_) {
        const Alert* current = findAlert(alerts, old);
        if (current == nullptr) {
            // The alert of a lost track goes away only by being acknowledged.
            addAlertEvent(old,
                          old.trackLost ? EventType::AlertAcknowledged : EventType::AlertCleared,
                          now_s);
        } else if (current->acknowledged && !old.acknowledged) {
            addAlertEvent(*current, EventType::AlertAcknowledged, now_s);
        }
    }
    for (const Alert& a : alerts) {
        if (findAlert(previousAlerts_, a) == nullptr) {
            addAlertEvent(a, EventType::AlertRaised, now_s);
        }
    }
    previousAlerts_ = alerts;
}

void EventLog::observeSystem(const RadarSettings& settings, const std::vector<SystemAlarm>& alarms,
                             double now_s) {
    if (previousSettings_ && *previousSettings_ != settings) {
        LogEntry e;
        e.type = EventType::RadarConfigured;
        e.time_s = now_s;
        e.settings = settings;
        append(events_, e, kMaxEvents);
    }
    previousSettings_ = settings;

    // There is at most one alarm per unit.
    const auto find = [](const std::vector<SystemAlarm>& list, Subsystem unit) {
        const auto it = std::find_if(list.begin(), list.end(),
                                     [unit](const SystemAlarm& a) { return a.unit == unit; });
        return it == list.end() ? nullptr : &*it;
    };
    for (Subsystem unit : kSubsystems) {
        const SystemAlarm* old = find(previousAlarms_, unit);
        const SystemAlarm* current = find(alarms, unit);
        if (current == nullptr) {
            if (old != nullptr) {
                // A recovered alarm goes away only by being acknowledged.
                addSystemEvent(*old,
                               old->recovered ? EventType::AlertAcknowledged
                                              : EventType::AlertCleared,
                               now_s);
            }
            continue;
        }
        const bool sameFault = old != nullptr && old->health == current->health &&
                               old->raised_s == current->raised_s &&
                               (current->recovered || !old->recovered);
        if (!sameFault) {
            addSystemEvent(*current, EventType::AlertRaised, now_s);
            continue;
        }
        if (current->acknowledged && !old->acknowledged) {
            addSystemEvent(*current, EventType::AlertAcknowledged, now_s);
        }
        if (current->recovered && !old->recovered) {
            addSystemEvent(*current, EventType::AlertCleared, now_s);
        }
    }
    previousAlarms_ = alarms;
}

void EventLog::observeClassification(const Track& t, TargetClass targetClass, double confidence,
                                     double now_s) {
    const auto it = records_.find(t.trackNumber);
    if (it == records_.end() || it->second.internalId != t.internalId) {
        return;  // not observed yet
    }
    TrackRecord& record = it->second;
    LogEntry e = record.current;
    e.type = EventType::Classified;
    e.time_s = now_s;
    e.targetClass = targetClass;
    e.classConfidence = confidence;
    append(record.entries, e, kMaxEntriesPerTrack);
    append(events_, e, kMaxEvents);
}

void EventLog::addSystemEvent(const SystemAlarm& alarm, EventType type, double now_s) {
    LogEntry e;
    e.type = type;
    e.time_s = now_s;
    e.system = alarm;
    append(events_, e, kMaxEvents);
}

void EventLog::addEvent(TrackRecord& record, EventType type, double now_s) {
    LogEntry e = record.current;
    e.type = type;
    e.time_s = now_s;
    append(record.entries, e, kMaxEntriesPerTrack);
    if (type != EventType::TrackCoasting && type != EventType::TrackResumed) {
        append(events_, e, kMaxEvents);
    }
}

void EventLog::addAlertEvent(const Alert& alert, EventType type, double now_s) {
    const auto it = records_.find(alert.trackNumber);
    LogEntry e;
    if (it != records_.end()) {
        e = it->second.current;
    }
    e.trackNumber = alert.trackNumber;
    e.type = type;
    e.alert = alert.type;
    e.time_s = now_s;
    // From the alert, not the track: the code may have changed since.
    e.squawk = alert.squawk;
    e.identity = alert.identity;
    if (it != records_.end()) {
        append(it->second.entries, e, kMaxEntriesPerTrack);
    }
    append(events_, e, kMaxEvents);
}

void EventLog::append(std::deque<LogEntry>& list, LogEntry entry, std::size_t limit) {
    entry.sequence = nextSequence_++;
    list.push_back(entry);
    while (list.size() > limit) {
        list.pop_front();
    }
}

}  // namespace radar
