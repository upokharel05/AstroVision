#pragma once
/// @file sun.hpp
/// Low-precision Sun position and satellite illumination.
///
/// Sun: Vallado, Fundamentals of Astrodynamics and Applications, Algorithm 29 (accuracy about
/// 0.01°, valid roughly 1950-2050). With T Julian centuries since J2000.0:
///
///   λ_M = 280.460° + 36000.771° T                          mean longitude
///   M   = 357.5291092° + 35999.05034° T                    mean anomaly
///   λ   = λ_M + 1.914666471° sin M + 0.019994643° sin 2M   ecliptic longitude
///   r   = 1.000140612 − 0.016708617 cos M − 0.000139589 cos 2M   [AU]
///   ε   = 23.439291° − 0.0130042° T                        obliquity of the ecliptic
///   r⊙  = r (cos λ, cos ε sin λ, sin ε sin λ)              mean equator and equinox of date
///
/// Approximations, both inside the 0.01° budget:
///   * T is taken from UT1 instead of TDB: |TDB − UT1| ≈ 69 s moves the Sun by ≈ 0.0008°.
///   * The mean-of-date vector is used as TEME: they differ by nutation and the equation of
///     the equinoxes, ≤ ~20″ ≈ 0.006°.
/// Validated against JPL DE421 (engine/tests/python/test_sun_passes_skyfield.py).

#include <astrovision/time.hpp>
#include <astrovision/vec3.hpp>

namespace astrovision {

inline constexpr double kAstronomicalUnitKm = 149597870.700; // IAU 2012

/// Geocentric Sun position [km], mean equator and equinox of date (≈ TEME, see above).
[[nodiscard]] Vec3 sun_position_mod_km(const JulianDate& jd_ut1);

/// Earth radius used for the shadow test [km] (WGS-84 equatorial; Earth as a sphere).
inline constexpr double kShadowEarthRadiusKm = 6378.137;

/// True if the Sun's centre is visible from the satellite, i.e. the segment from the satellite
/// to the Sun does not pass through the Earth (a sphere of radius kShadowEarthRadiusKm). Both
/// vectors are geocentric, in the same frame. This is the "Sun-centre" criterion (also used by
/// Skyfield). Because the Sun has a finite disc, a LEO satellite spends ~8 s in penumbra
/// around each boundary, so this is exact to within a few seconds of physical reality.
[[nodiscard]] bool is_sunlit(const Vec3& r_sat_km, const Vec3& r_sun_km);

} // namespace astrovision
