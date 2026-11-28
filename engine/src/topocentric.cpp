#include <astrovision/constants.hpp>
#include <astrovision/error.hpp>
#include <astrovision/topocentric.hpp>

#include <cmath>

namespace astrovision {

namespace {

Mat3 enu_basis(const Geodetic& site) {
    const double sl = std::sin(site.latitude_rad);
    const double cl = std::cos(site.latitude_rad);
    const double so = std::sin(site.longitude_rad);
    const double co = std::cos(site.longitude_rad);
    return Mat3{{Vec3{-so, co, 0.0}, Vec3{-sl * co, -sl * so, cl}, Vec3{cl * co, cl * so, sl}}};
}

} // namespace

Observer::Observer(const Geodetic& site)
    : site_(site), position_(geodetic_to_ecef(site)), itrf_to_enu_(enu_basis(site)) {}

LookAngles look_angles(const Observer& observer, const EcefState& satellite) {
    const Vec3 rho = satellite.position_km - observer.position_itrf_km();
    const double range = norm(rho);
    if (!(range > 0.0) || !std::isfinite(range)) {
        throw InvalidArgumentError("satellite position must be finite and differ from the observer");
    }
    const Vec3 enu = observer.itrf_to_enu() * rho;
    double azimuth = std::atan2(enu.x, enu.y);
    if (azimuth < 0.0) {
        azimuth += kTwoPi;
    }
    if (azimuth >= kTwoPi) { // a tiny negative value plus 2π can round to exactly 2π
        azimuth = 0.0;
    }
    const double elevation = std::atan2(enu.z, std::hypot(enu.x, enu.y));
    const double range_rate = dot(rho, satellite.velocity_km_s) / range;
    return LookAngles{azimuth, elevation, range, range_rate, enu};
}

} // namespace astrovision
