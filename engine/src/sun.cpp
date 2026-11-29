#include <astrovision/constants.hpp>
#include <astrovision/sun.hpp>

#include <algorithm>
#include <cmath>

namespace astrovision {

Vec3 sun_position_mod_km(const JulianDate& jd_ut1) {
    const double t = julian_centuries_since_j2000(jd_ut1);
    const double mean_longitude = std::fmod(280.460 + 36000.771 * t, 360.0) * kDegToRad;
    const double mean_anomaly = std::fmod(357.5291092 + 35999.05034 * t, 360.0) * kDegToRad;
    const double ecliptic_longitude = mean_longitude +
                                      (1.914666471 * std::sin(mean_anomaly) +
                                       0.019994643 * std::sin(2.0 * mean_anomaly)) *
                                          kDegToRad;
    const double distance_au = 1.000140612 - 0.016708617 * std::cos(mean_anomaly) -
                               0.000139589 * std::cos(2.0 * mean_anomaly);
    const double obliquity = (23.439291 - 0.0130042 * t) * kDegToRad;
    const double r = distance_au * kAstronomicalUnitKm;
    return Vec3{r * std::cos(ecliptic_longitude),
                r * std::cos(obliquity) * std::sin(ecliptic_longitude),
                r * std::sin(obliquity) * std::sin(ecliptic_longitude)};
}

bool is_sunlit(const Vec3& r_sat_km, const Vec3& r_sun_km) {
    // Closest approach of the segment r_sat + s·(r_sun − r_sat), s ∈ [0, 1], to the centre.
    const Vec3 d = r_sun_km - r_sat_km;
    const double s = std::clamp(-dot(r_sat_km, d) / dot(d, d), 0.0, 1.0);
    const Vec3 closest = r_sat_km + s * d;
    return norm(closest) >= kShadowEarthRadiusKm;
}

} // namespace astrovision
