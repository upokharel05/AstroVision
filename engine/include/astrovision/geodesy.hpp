#pragma once
/// @file geodesy.hpp
/// WGS-84 geodetic coordinates ↔ Earth-fixed (ITRF) Cartesian coordinates.
///
/// Geodetic latitude φ is the angle between the equatorial plane and the *ellipsoid normal*,
/// not the direction to the Earth's centre (that is geocentric latitude). The two differ by
/// up to 0.1924° at 45°, which is about 21 km on the ground. With the prime-vertical radius
/// of curvature N(φ) = a / √(1 − e² sin²φ):
///
///   x = (N + h) cos φ cos λ,   y = (N + h) cos φ sin λ,   z = (N (1 − e²) + h) sin φ
///
/// The inverse uses Bowring's iteration (Bowring 1976, Survey Review 23(181)), which converges
/// to the exact solution; see ecef_to_geodetic().

#include <astrovision/vec3.hpp>

namespace astrovision {

/// A point relative to the WGS-84 ellipsoid.
struct Geodetic {
    double latitude_rad{0.0};  ///< geodetic latitude φ, in [−π/2, π/2]
    double longitude_rad{0.0}; ///< longitude λ, east positive, in (−π, π]
    double height_km{0.0};     ///< height above the ellipsoid h (not above mean sea level)

    /// @throws InvalidArgumentError unless |lat| <= 90° and all values are finite.
    /// The longitude is normalised to (−180°, 180°].
    [[nodiscard]] static Geodetic from_degrees(double latitude_deg, double longitude_deg,
                                               double height_km);
};

/// Geodetic → ITRF position [km] (closed form).
/// @throws InvalidArgumentError for non-finite input or |latitude| > π/2.
[[nodiscard]] Vec3 geodetic_to_ecef(const Geodetic& g);

/// ITRF position [km] → geodetic.
///
/// Bowring's iteration: with reduced latitude β (tan β = (1 − f) tan φ), every point on the
/// ellipsoid normal through the surface point of reduced latitude β satisfies
///   tan φ = (z + e'² b sin³β) / (p − e² a cos³β),   p = √(x² + y²),
/// because that normal passes through the evolute point (e² a cos³β, −e'² b sin³β). Iterating
/// to the fixed point gives the exact geodetic latitude; two iterations already give
/// sub-millimetre accuracy and we iterate to machine precision. Height uses the form
///   h = p cos φ + (z + e² N sin φ) sin φ − N,
/// which is numerically stable at every latitude (unlike p/cos φ − N near the poles).
///
/// On the polar axis (p = 0) the longitude is undefined and reported as 0.
/// @throws InvalidArgumentError for non-finite input or points within 1 km of the centre,
/// where geodetic coordinates are not meaningful.
[[nodiscard]] Geodetic ecef_to_geodetic(const Vec3& r_itrf_km);

/// Geocentric latitude of an ITRF position: atan2(z, p) [rad].
[[nodiscard]] double geocentric_latitude(const Vec3& r_itrf_km);

} // namespace astrovision
