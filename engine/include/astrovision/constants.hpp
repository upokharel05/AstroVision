#pragma once
/// @file constants.hpp
/// Mathematical and geophysical constants.
///
/// Two Earth models are deliberately kept apart:
///  - WGS-72 is used ONLY inside SGP4, because GP element sets are fitted with WGS-72 constants.
///  - WGS-84 is used for all geodetic work (observer sites, latitude/longitude/altitude).
/// Mixing them up gives errors that look plausible but are wrong. See docs/adr/0002.

#include <numbers>

namespace astrovision {

inline constexpr double kPi = std::numbers::pi;
inline constexpr double kTwoPi = 2.0 * std::numbers::pi;
inline constexpr double kDegToRad = std::numbers::pi / 180.0;
inline constexpr double kRadToDeg = 180.0 / std::numbers::pi;

inline constexpr double kSecondsPerDay = 86400.0;
inline constexpr double kMinutesPerDay = 1440.0;
inline constexpr double kDaysPerJulianCentury = 36525.0;

/// Julian date of the J2000.0 epoch (2000-01-01 12:00:00 TT; used here on the UT1 scale for GMST).
inline constexpr double kJdJ2000 = 2451545.0;
/// Julian date of the Unix epoch, 1970-01-01T00:00:00 UTC.
inline constexpr double kJdUnixEpoch = 2440587.5;

/// Nominal mean angular velocity of the Earth [rad/s]. This is the value Vallado uses in
/// teme2ecef (7.29211514670698e-5) for the omega × r term of the TEME→PEF velocity transform.
inline constexpr double kEarthRotationRate = 7.29211514670698e-5;

/// WGS-72 constants as used by SGP4 (Vallado et al. 2006, `getgravconst(wgs72)`).
namespace wgs72 {
inline constexpr double kMu = 398600.8;             ///< Gravitational parameter [km^3/s^2]
inline constexpr double kRadius = 6378.135;         ///< Equatorial radius [km]
inline constexpr double kJ2 = 0.001082616;          ///< Second zonal harmonic
inline constexpr double kJ3 = -0.00000253881;       ///< Third zonal harmonic
inline constexpr double kJ4 = -0.00000165597;       ///< Fourth zonal harmonic
} // namespace wgs72

/// WGS-84 reference ellipsoid (NIMA TR8350.2).
namespace wgs84 {
inline constexpr double kSemiMajorAxis = 6378.137;               ///< a [km]
inline constexpr double kFlattening = 1.0 / 298.257223563;       ///< f
inline constexpr double kEccentricitySq = kFlattening * (2.0 - kFlattening); ///< e^2 = f(2-f)
inline constexpr double kSemiMinorAxis = kSemiMajorAxis * (1.0 - kFlattening); ///< b [km]
} // namespace wgs84

} // namespace astrovision
