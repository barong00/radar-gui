#include "core/SystemMonitor.h"

#include <algorithm>
#include <utility>

namespace radar {

void SystemMonitor::update(const SensorStatus& status, double now_s) {
    std::vector<SystemAlarm> next;
    for (Subsystem unit : kSubsystems) {
        const Health health = status.of(unit);
        const SystemAlarm* old = find(unit);
        if (health != Health::Ok) {
            const bool same = old != nullptr && old->health == health && !old->recovered;
            next.push_back(same ? *old : SystemAlarm{unit, health, now_s, false, false});
        } else if (old != nullptr && !old->acknowledged) {
            next.push_back(*old);
            next.back().recovered = true;
        }
    }
    alarms_ = std::move(next);
}

void SystemMonitor::acknowledgeAll() {
    for (SystemAlarm& a : alarms_) {
        a.acknowledged = true;
    }
    alarms_.erase(std::remove_if(alarms_.begin(), alarms_.end(),
                                 [](const SystemAlarm& a) { return a.recovered; }),
                  alarms_.end());
}

const SystemAlarm* SystemMonitor::find(Subsystem unit) const {
    const auto it = std::find_if(alarms_.begin(), alarms_.end(),
                                 [unit](const SystemAlarm& a) { return a.unit == unit; });
    return it == alarms_.end() ? nullptr : &*it;
}

bool SystemMonitor::hasUnacknowledged(Subsystem unit) const {
    const SystemAlarm* a = find(unit);
    return a != nullptr && !a->acknowledged;
}

int SystemMonitor::unacknowledgedCount() const {
    return static_cast<int>(std::count_if(alarms_.begin(), alarms_.end(),
                                          [](const SystemAlarm& a) { return !a.acknowledged; }));
}

}  // namespace radar
