#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "core/Tracker.h"

namespace radar {

enum class AlertType : std::uint8_t {
    Emergency,      // SSR 7500 / 7600 / 7700
    ZoneViolation,  // unknown or hostile track inside the protected range
};

const char* toString(AlertType type);

struct Alert {
    int trackNumber{0};
    AlertType type{AlertType::Emergency};
    double raised_s{0.0};
    bool acknowledged{false};
    bool trackLost{false};  // the track was dropped before anyone acknowledged

    // What the track looked like when last seen, so the alert can still be
    // described after the track itself is gone.
    Identity identity{Identity::Unknown};
    std::optional<std::uint16_t> squawk;
};

// Raises, keeps and clears operator alerts, and remembers which ones the
// operator has acknowledged.
//
// Life cycle of an alert:
//   condition becomes true  -> alert raised, unacknowledged (display blinks)
//   operator acknowledges   -> still listed, but steady (no blinking)
//   condition becomes false -> alert removed
//   condition true again    -> a *new* unacknowledged alert
//
// Two cases must not slip past the operator:
//   emergency code changes  -> a *new* alert: acknowledging 7600 (radio
//                              failure) says nothing about a later 7700
//   track is dropped        -> an unacknowledged alert stays, marked
//                              trackLost, until acknowledged
//
// Qt-free so the rules can be unit tested; the GUI only presents them.
class AlertMonitor {
public:
    explicit AlertMonitor(double zoneRange_m = 37'040.0);  // 20 NM

    void setZoneRange(double metres) { zoneRange_m_ = metres; }
    double zoneRange() const { return zoneRange_m_; }

    // Re-evaluate all alert conditions against the current tracks.
    void update(const std::vector<Track>& tracks, double now_s);

    // Acknowledge every alert of one track. Returns false if it had none.
    bool acknowledge(int trackNumber);
    void acknowledgeAll();
    void clear() { alerts_.clear(); }

    const std::vector<Alert>& alerts() const { return alerts_; }
    bool hasAlert(int trackNumber) const;
    bool hasUnacknowledged(int trackNumber) const;
    int unacknowledgedCount() const;

    // The rules themselves, public so views and tests use the same definition.
    static bool isEmergency(const Track& t);
    bool isZoneViolation(const Track& t, double now_s) const;

private:
    void raiseOrKeep(std::vector<Alert>& next, const Track& t, AlertType type, double now_s) const;
    void removeAcknowledgedLost();

    double zoneRange_m_;
    std::vector<Alert> alerts_;
};

}  // namespace radar
