#pragma once

#include "core/Tracker.h"

// Display policy: which tracks demand operator attention. Shared by the
// scope (visual cue) and the main window (alert banner) so both agree.
namespace alerts {

inline bool isZoneViolation(const radar::Track& t, double alertRange_m) {
    const bool unfriendly =
        t.identity == radar::Identity::Unknown || t.identity == radar::Identity::Hostile;
    return t.isDisplayed() && unfriendly && t.position.norm() < alertRange_m;
}

inline bool needsAttention(const radar::Track& t, double alertRange_m) {
    return t.isDisplayed() && (t.isEmergency() || isZoneViolation(t, alertRange_m));
}

}  // namespace alerts
