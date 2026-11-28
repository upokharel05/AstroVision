#pragma once
/// @file topocentric.hpp
/// Observer-centred look angles: azimuth, elevation, range and range-rate.
///
/// With ρ = r_sat − r_obs (both ITRF) and the local East-North-Up basis at the observer's
/// *geodetic* latitude φ (the ellipsoid normal is "up"):
///
///   ê = (−sin λ, cos λ, 0)
///   n̂ = (−sin φ cos λ, −sin φ sin λ, cos φ)
///   û = (cos φ cos λ, cos φ sin λ, sin φ)
///
///   Az = atan2(ρ·ê, ρ·n̂)             measured from north through east, in [0, 2π)
///   El = atan2(ρ·û, √((ρ·ê)² + (ρ·n̂)²))
///   ρ̇  = ρ · v_sat / |ρ|            (the observer is at rest in ITRF)
///
/// Elevation is *geometric*: atmospheric refraction, which raises apparent elevation by
/// ~0.57° at the horizon and less than 0.01° above 45°, is not applied.

#include <astrovision/frames.hpp>
#include <astrovision/geodesy.hpp>
#include <astrovision/vec3.hpp>

namespace astrovision {

/// A ground observer, with its ITRF position and ENU basis precomputed.
class Observer {
public:
    explicit Observer(const Geodetic& site);

    [[nodiscard]] const Geodetic& site() const noexcept { return site_; }
    [[nodiscard]] const Vec3& position_itrf_km() const noexcept { return position_; }
    /// Rows are ê, n̂, û expressed in ITRF: enu = itrf_to_enu() * (r − r_obs).
    [[nodiscard]] const Mat3& itrf_to_enu() const noexcept { return itrf_to_enu_; }

private:
    Geodetic site_;
    Vec3 position_;
    Mat3 itrf_to_enu_;
};

struct LookAngles {
    double azimuth_rad;     ///< [0, 2π), from north through east; 0 at the zenith
    double elevation_rad;   ///< [−π/2, π/2], geometric (no refraction)
    double range_km;        ///< |ρ|
    double range_rate_km_s; ///< d|ρ|/dt; negative while approaching
    Vec3 enu_km;            ///< ρ in East-North-Up
};

/// Look angles from `observer` to a satellite state given in ITRF.
/// @throws InvalidArgumentError if the satellite coincides with the observer.
[[nodiscard]] LookAngles look_angles(const Observer& observer, const EcefState& satellite);

} // namespace astrovision
