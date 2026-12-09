#pragma once

// Unit conventions used throughout the code base:
//   * Internally everything is SI: metres, seconds, metres/second.
//   * Angles in the domain model are degrees, bearing measured clockwise
//     from true north (the convention radar operators use).
//   * Conversion to operator units (NM, knots, flight level) happens only at
//     the presentation edge, using the helpers below.

namespace radar::units {

inline constexpr double kPi = 3.14159265358979323846;

inline constexpr double kMetresPerNauticalMile = 1852.0;
inline constexpr double kMetresPerSecondPerKnot = kMetresPerNauticalMile / 3600.0;
inline constexpr double kMetresPerFoot = 0.3048;

constexpr double degToRad(double deg) { return deg * kPi / 180.0; }
constexpr double radToDeg(double rad) { return rad * 180.0 / kPi; }

constexpr double metresToNm(double m) { return m / kMetresPerNauticalMile; }
constexpr double nmToMetres(double nm) { return nm * kMetresPerNauticalMile; }

constexpr double mpsToKnots(double mps) { return mps / kMetresPerSecondPerKnot; }
constexpr double knotsToMps(double kt) { return kt * kMetresPerSecondPerKnot; }

// Flight level = pressure altitude in hundreds of feet.
constexpr double feetToFlightLevel(double ft) { return ft / 100.0; }

}  // namespace radar::units
