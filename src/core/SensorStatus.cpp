#include "core/SensorStatus.h"

#include <algorithm>

namespace radar {

const char* toString(RadarMode mode) {
    switch (mode) {
        case RadarMode::Standby: return "Standby";
        case RadarMode::Operate: return "Operate";
    }
    return "?";
}

const char* toString(Subsystem unit) {
    switch (unit) {
        case Subsystem::Antenna:         return "Antenna";
        case Subsystem::Transmitter:     return "Transmitter";
        case Subsystem::Receiver:        return "Receiver";
        case Subsystem::SignalProcessor: return "Signal processor";
    }
    return "?";
}

const char* toString(Health health) {
    switch (health) {
        case Health::Ok:       return "OK";
        case Health::Degraded: return "Degraded";
        case Health::Failed:   return "Failed";
    }
    return "?";
}

bool SensorStatus::detecting() const {
    return settings.mode == RadarMode::Operate &&
           std::find(health.begin(), health.end(), Health::Failed) == health.end();
}

}  // namespace radar
