#include "core/AlertMonitor.h"

#include <algorithm>

namespace radar {

const char* toString(AlertType type) {
    switch (type) {
        case AlertType::Emergency:     return "Emergency";
        case AlertType::ZoneViolation: return "Zone violation";
    }
    return "?";
}

AlertMonitor::AlertMonitor(double zoneRange_m) : zoneRange_m_(zoneRange_m) {}

bool AlertMonitor::isEmergency(const Track& t) { return t.isDisplayed() && t.isEmergency(); }

bool AlertMonitor::isZoneViolation(const Track& t, double now_s) const {
    const bool unfriendly = t.identity == Identity::Unknown || t.identity == Identity::Hostile;
    return t.isDisplayed() && unfriendly && t.predict(now_s).norm() < zoneRange_m_;
}

void AlertMonitor::raiseOrKeep(std::vector<Alert>& next, int trackNumber, AlertType type,
                               double now_s) const {
    auto existing = std::find_if(alerts_.begin(), alerts_.end(), [&](const Alert& a) {
        return a.trackNumber == trackNumber && a.type == type;
    });
    // Keep the original raise time and acknowledgement state.
    next.push_back(existing != alerts_.end() ? *existing
                                             : Alert{trackNumber, type, now_s, false});
}

void AlertMonitor::update(const std::vector<Track>& tracks, double now_s) {
    std::vector<Alert> next;
    for (const Track& t : tracks) {
        if (isEmergency(t)) {
            raiseOrKeep(next, t.trackNumber, AlertType::Emergency, now_s);
        }
        if (isZoneViolation(t, now_s)) {
            raiseOrKeep(next, t.trackNumber, AlertType::ZoneViolation, now_s);
        }
    }
    // Oldest first: the operator deals with alerts in the order they arose.
    std::stable_sort(next.begin(), next.end(),
                     [](const Alert& a, const Alert& b) { return a.raised_s < b.raised_s; });
    alerts_ = std::move(next);
}

bool AlertMonitor::acknowledge(int trackNumber) {
    bool found = false;
    for (Alert& a : alerts_) {
        if (a.trackNumber == trackNumber) {
            a.acknowledged = true;
            found = true;
        }
    }
    return found;
}

void AlertMonitor::acknowledgeAll() {
    for (Alert& a : alerts_) {
        a.acknowledged = true;
    }
}

bool AlertMonitor::hasAlert(int trackNumber) const {
    return std::any_of(alerts_.begin(), alerts_.end(),
                       [&](const Alert& a) { return a.trackNumber == trackNumber; });
}

bool AlertMonitor::hasUnacknowledged(int trackNumber) const {
    return std::any_of(alerts_.begin(), alerts_.end(), [&](const Alert& a) {
        return a.trackNumber == trackNumber && !a.acknowledged;
    });
}

int AlertMonitor::unacknowledgedCount() const {
    return static_cast<int>(std::count_if(alerts_.begin(), alerts_.end(),
                                          [](const Alert& a) { return !a.acknowledged; }));
}

}  // namespace radar
