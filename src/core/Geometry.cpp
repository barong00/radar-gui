#include "core/Geometry.h"

#include "core/Units.h"

namespace radar {

double normalizeBearing(double deg) {
    double r = std::fmod(deg, 360.0);
    if (r < 0.0) {
        r += 360.0;
    }
    // fmod of a tiny negative number can round to exactly 360.0.
    return r >= 360.0 ? 0.0 : r;
}

double bearingDifference(double a_deg, double b_deg) {
    double d = normalizeBearing(a_deg - b_deg);
    return d > 180.0 ? d - 360.0 : d;
}

Vec2 toCartesian(Polar p) {
    const double b = units::degToRad(p.bearing_deg);
    return {p.range_m * std::sin(b), p.range_m * std::cos(b)};
}

Polar toPolar(Vec2 v) {
    // atan2(x, y) (note the swapped arguments) yields a compass bearing.
    return {v.norm(), normalizeBearing(units::radToDeg(std::atan2(v.x, v.y)))};
}

double headingOf(Vec2 velocity) { return toPolar(velocity).bearing_deg; }

bool bearingInSweep(double bearing_deg, double start_deg, double sweep_deg) {
    if (sweep_deg >= 360.0) {
        return true;
    }
    if (sweep_deg <= 0.0) {
        return false;
    }
    const double offset = normalizeBearing(bearing_deg - start_deg);
    return offset < sweep_deg;
}

}  // namespace radar
