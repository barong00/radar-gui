#pragma once

#include <QString>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

#include "core/SensorStatus.h"

// Validation of command line values. Each parser returns std::nullopt for
// anything the application cannot honour, so main() can refuse to start
// instead of silently running with a different value.
namespace options {

// The operator's range scales, shared by the scope, the range box and --range.
inline constexpr std::array<int, 5> kRangeScalesNm{5, 10, 20, 40, 80};

inline std::optional<std::uint32_t> parseSeed(const QString& text) {
    bool ok = false;
    const std::uint32_t value = text.toUInt(&ok);
    return ok ? std::optional<std::uint32_t>(value) : std::nullopt;
}

inline std::optional<int> parseRangeNm(const QString& text) {
    bool ok = false;
    const int value = text.toInt(&ok);
    const bool known =
        std::find(kRangeScalesNm.begin(), kRangeScalesNm.end(), value) != kRangeScalesNm.end();
    return ok && known ? std::optional<int>(value) : std::nullopt;
}

inline std::optional<double> parseWarmup(const QString& text) {
    bool ok = false;
    const double value = text.toDouble(&ok);
    return ok && std::isfinite(value) && value >= 0.0 ? std::optional<double>(value)
                                                      : std::nullopt;
}

// --fault: antenna, transmitter, receiver or processor.
inline std::optional<radar::Subsystem> parseSubsystem(const QString& text) {
    const QString name = text.trimmed().toLower();
    if (name == "antenna") return radar::Subsystem::Antenna;
    if (name == "transmitter") return radar::Subsystem::Transmitter;
    if (name == "receiver") return radar::Subsystem::Receiver;
    if (name == "processor") return radar::Subsystem::SignalProcessor;
    return std::nullopt;
}

}  // namespace options
