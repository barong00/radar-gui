#pragma once

#include <vector>

#include "core/SensorStatus.h"

namespace radar {

struct SystemAlarm {
    Subsystem unit{Subsystem::Antenna};
    Health health{Health::Failed};  // the fault that raised the alarm
    double raised_s{0.0};
    bool acknowledged{false};
    bool recovered{false};  // the unit works again, but nobody acknowledged the fault
};

// Raises and keeps alarms about the radar itself. Same life cycle as the track
// alerts in AlertMonitor: an acknowledged alarm stays listed until the unit
// works again, and an unacknowledged one stays even after that.
//
// At most one alarm per unit. A fault that changes (degraded, then failed) is
// a new alarm that replaces the old one.
class SystemMonitor {
public:
    void update(const SensorStatus& status, double now_s);
    void acknowledgeAll();

    const std::vector<SystemAlarm>& alarms() const { return alarms_; }
    const SystemAlarm* find(Subsystem unit) const;
    bool hasUnacknowledged(Subsystem unit) const;
    int unacknowledgedCount() const;

private:
    std::vector<SystemAlarm> alarms_;
};

}  // namespace radar
