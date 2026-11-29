#include <astrovision/batch.hpp>
#include <astrovision/sun.hpp>

#include <limits>
#include <utility>

namespace astrovision {

BatchSky PropagatorBatch::sky_at(const Observer& observer, UtcTime t_utc,
                                 const FrameOptions& options) const {
    const TemeEcefTransform transform(t_utc, options);
    const Vec3 sun_teme = sun_position_mod_km(ut1_julian_date(t_utc, options.eop.ut1_minus_utc_s));
    const Vec3 sun_itrf = transform.to_ecef({sun_teme, {0.0, 0.0, 0.0}}).position_km;
    constexpr double nan = std::numeric_limits<double>::quiet_NaN();

    BatchSky out;
    const std::size_t n = propagators_.size();
    out.status.reserve(n);
    out.azimuth_rad.reserve(n);
    out.elevation_rad.reserve(n);
    out.range_km.reserve(n);
    out.range_rate_km_s.reserve(n);
    out.sunlit.reserve(n);
    for (const Sgp4Propagator& prop : propagators_) {
        const Sgp4Sample sample = prop.propagate_checked(t_utc);
        out.status.push_back(sample.status);
        if (!sample.ok()) {
            out.azimuth_rad.push_back(nan);
            out.elevation_rad.push_back(nan);
            out.range_km.push_back(nan);
            out.range_rate_km_s.push_back(nan);
            out.sunlit.push_back(false);
            continue;
        }
        const EcefState ecef = transform.to_ecef(sample.state);
        const LookAngles la = look_angles(observer, ecef);
        out.azimuth_rad.push_back(la.azimuth_rad);
        out.elevation_rad.push_back(la.elevation_rad);
        out.range_km.push_back(la.range_km);
        out.range_rate_km_s.push_back(la.range_rate_km_s);
        out.sunlit.push_back(is_sunlit(ecef.position_km, sun_itrf));
    }
    return out;
}

PropagatorBatch::PropagatorBatch(std::vector<Sgp4Propagator> propagators)
    : propagators_(std::move(propagators)) {}

BatchPositions PropagatorBatch::positions_at(UtcTime t_utc, const FrameOptions& options) const {
    const TemeEcefTransform transform(t_utc, options); // once for the whole batch
    constexpr double nan = std::numeric_limits<double>::quiet_NaN();
    const Vec3 nan3{nan, nan, nan};

    BatchPositions out;
    const std::size_t n = propagators_.size();
    out.status.reserve(n);
    out.position_itrf_km.reserve(n);
    out.velocity_itrf_km_s.reserve(n);
    out.geodetic.reserve(n);
    for (const Sgp4Propagator& prop : propagators_) {
        const Sgp4Sample sample = prop.propagate_checked(t_utc); // failures are permanent
        out.status.push_back(sample.status);
        if (!sample.ok()) {
            out.position_itrf_km.push_back(nan3);
            out.velocity_itrf_km_s.push_back(nan3);
            out.geodetic.push_back(Geodetic{nan, nan, nan});
            continue;
        }
        const EcefState ecef = transform.to_ecef(sample.state);
        out.position_itrf_km.push_back(ecef.position_km);
        out.velocity_itrf_km_s.push_back(ecef.velocity_km_s);
        out.geodetic.push_back(ecef_to_geodetic(ecef.position_km));
    }
    return out;
}

} // namespace astrovision
