#include <astrovision/batch.hpp>

#include <limits>
#include <utility>

namespace astrovision {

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
