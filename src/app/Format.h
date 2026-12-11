#pragma once

#include <QString>

#include <cmath>
#include <cstdint>
#include <optional>

#include "core/SensorStatus.h"
#include "core/TrackClassifier.h"
#include "core/Units.h"

// Text formatting shared by the scope, the track list and the details panel.
namespace format {

// Bearing as "000.0" .. "359.9". Rounds before wrapping, because 359.96
// would otherwise be shown as "360.0".
inline QString bearing(double deg) {
    const long long tenths = ((std::llround(deg * 10.0) % 3600) + 3600) % 3600;
    return QString("%1").arg(static_cast<double>(tenths) / 10.0, 5, 'f', 1, QChar('0'));
}

inline QString trackNumber(int tn) { return QString("%1").arg(tn, 4, 10, QChar('0')); }

inline QString squawk(std::optional<std::uint16_t> code) {
    return code ? QString("%1").arg(*code, 4, 10, QChar('0')) : QString("none");
}

// Time since the start of the scenario as "hh:mm:ss".
inline QString simTime(double seconds) {
    const int s = static_cast<int>(seconds);
    return QString("%1:%2:%3")
        .arg(s / 3600, 2, 10, QChar('0'))
        .arg((s / 60) % 60, 2, 10, QChar('0'))
        .arg(s % 60, 2, 10, QChar('0'));
}

// Classification as the operator reads it: "UAV 87 %", "Unknown", "..." while
// the track is too new, "n/a" without a model.
inline QString classification(const std::optional<radar::Classification>& c, bool available) {
    if (!available) {
        return "n/a";
    }
    if (!c) {
        return QString::fromUtf8("\u2026");  // ellipsis: not enough updates yet
    }
    if (c->targetClass == radar::TargetClass::Unknown) {
        return "Unknown";
    }
    return QString("%1 %2 %").arg(radar::toString(c->targetClass)).arg(std::lround(c->confidence * 100.0));
}

// One letter for the scope symbol: A, H, U, or ? for Unknown.
inline QString classLetter(radar::TargetClass c) {
    switch (c) {
        case radar::TargetClass::Aircraft:   return "A";
        case radar::TargetClass::Helicopter: return "H";
        case radar::TargetClass::UAV:        return "U";
        case radar::TargetClass::Unknown:    return "?";
    }
    return "?";
}

inline QString rpm(double rotationPeriod_s) {
    return QString("%1 rpm").arg(60.0 / rotationPeriod_s, 0, 'g', 3);
}

inline QString rangeNm(double metres) {
    return QString("%1 NM").arg(std::lround(radar::units::metresToNm(metres)));
}

inline QString radarSettings(const radar::RadarSettings& s) {
    return QString("%1, %2, %3")
        .arg(QString(radar::toString(s.mode)).toUpper(), rpm(s.rotationPeriod_s),
             rangeNm(s.range_m));
}

}  // namespace format
