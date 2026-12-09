#pragma once

#include <QPointF>
#include <QSizeF>

#include <algorithm>

#include "core/Geometry.h"

// Maps between world coordinates (metres east/north of the radar) and
// widget pixels for a north-up scope centred in the widget.
//
// Kept separate from PpiWidget so the arithmetic can be unit tested without
// creating any widgets (tests/ScopeProjectionTest.cpp).
class ScopeProjection {
public:
    ScopeProjection() = default;
    ScopeProjection(QSizeF widgetSize, double displayRange_m, double margin_px)
        : centre_(widgetSize.width() / 2.0, widgetSize.height() / 2.0),
          radius_px_(std::max(10.0, std::min(widgetSize.width(), widgetSize.height()) / 2.0 -
                                        margin_px)),
          displayRange_m_(displayRange_m) {}

    QPointF centre() const { return centre_; }
    double radiusPx() const { return radius_px_; }
    double displayRange() const { return displayRange_m_; }
    double pixelsPerMetre() const { return radius_px_ / displayRange_m_; }

    QPointF toScreen(radar::Vec2 world) const {
        const double k = pixelsPerMetre();
        // Screen y grows downwards, north (world +y) is up.
        return {centre_.x() + world.x * k, centre_.y() - world.y * k};
    }

    radar::Vec2 toWorld(QPointF screen) const {
        const double k = pixelsPerMetre();
        return {(screen.x() - centre_.x()) / k, (centre_.y() - screen.y()) / k};
    }

    // Unit vector on screen pointing along a compass bearing.
    static QPointF direction(double bearing_deg) {
        const radar::Vec2 v = radar::toCartesian({1.0, bearing_deg});
        return {v.x, -v.y};
    }

private:
    QPointF centre_{0.0, 0.0};
    double radius_px_{10.0};
    double displayRange_m_{1.0};
};
