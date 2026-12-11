#pragma once

#include <QColor>

#include "core/SensorStatus.h"
#include "core/Types.h"

// All display colours in one place.
//
// Identity colours follow the MIL-STD-2525 / APP-6 "light" fill palette so
// that an operator trained on standard symbology reads them without a
// legend: cyan friend, red hostile, green neutral, yellow unknown.
namespace theme {

inline const QColor kBackground{8, 14, 12};
inline const QColor kScopeFill{6, 22, 16};
inline const QColor kGrid{40, 110, 80};
inline const QColor kGridText{90, 170, 130};
inline const QColor kSweep{80, 255, 160};
inline const QColor kPlot{170, 255, 120};
inline const QColor kTruth{230, 130, 255};  // debug overlay, deliberately off-palette
inline const QColor kAlertRing{255, 160, 40};
inline const QColor kEmergency{255, 60, 60};
inline const QColor kSelection{255, 255, 255};
inline const QColor kOverlayText{180, 220, 200};

inline QColor identityColour(radar::Identity id) {
    switch (id) {
        case radar::Identity::Friend:  return {128, 224, 255};
        case radar::Identity::Hostile: return {255, 110, 110};
        case radar::Identity::Neutral: return {170, 255, 170};
        case radar::Identity::Unknown: return {255, 255, 128};
    }
    return Qt::white;
}

inline QColor healthColour(radar::Health h) {
    switch (h) {
        case radar::Health::Ok:       return {120, 220, 150};
        case radar::Health::Degraded: return kAlertRing;
        case radar::Health::Failed:   return kEmergency;
    }
    return Qt::white;
}

}  // namespace theme
