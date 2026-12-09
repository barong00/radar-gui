#pragma once

#include <cmath>

namespace radar {

// Local tangent-plane position relative to the radar site, in metres.
// x = east, y = north. A flat-earth approximation is adequate for the
// ~150 km coverage of this display (see docs/DESIGN.md).
struct Vec2 {
    double x{0.0};
    double y{0.0};

    constexpr Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(double s) const { return {x * s, y * s}; }
    constexpr Vec2& operator+=(Vec2 o) { x += o.x; y += o.y; return *this; }
    double norm() const { return std::hypot(x, y); }
};

// Radar-native measurement coordinates.
struct Polar {
    double range_m{0.0};
    double bearing_deg{0.0};  // clockwise from north, [0, 360)
};

// Wrap any angle into [0, 360).
double normalizeBearing(double deg);

// Smallest signed difference a - b in (-180, 180].
double bearingDifference(double a_deg, double b_deg);

Vec2 toCartesian(Polar p);
Polar toPolar(Vec2 v);

// Direction of travel of a velocity vector, degrees clockwise from north.
double headingOf(Vec2 velocity);

// True if `bearing` lies in the sector swept clockwise from `start` to `end`
// (start inclusive, end exclusive). Handles the 359 -> 0 wrap. A sweep of
// 360 degrees or more is represented by sweep_deg >= 360 and contains all.
bool bearingInSweep(double bearing_deg, double start_deg, double sweep_deg);

}  // namespace radar
