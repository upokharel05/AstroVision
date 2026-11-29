#pragma once
/// @file batch.hpp
/// Many satellites at one instant: SGP4 → TEME → ITRF → geodetic in a single call.
///
/// The per-instant frame transform (GMST, polar motion, Earth rate) is computed once and
/// applied to every satellite. Results are bit-identical to calling Sgp4Propagator::propagate,
/// teme_to_ecef and ecef_to_geodetic per satellite (verified in test_batch.cpp).

#include <astrovision/frames.hpp>
#include <astrovision/geodesy.hpp>
#include <astrovision/sgp4.hpp>
#include <astrovision/topocentric.hpp>

#include <cstddef>
#include <vector>

namespace astrovision {

/// Earth-fixed states of a batch at one instant, in batch order. Entries whose status is not
/// ok hold NaN coordinates.
struct BatchPositions {
    std::vector<Sgp4Status> status;
    std::vector<Vec3> position_itrf_km;
    std::vector<Vec3> velocity_itrf_km_s;
    std::vector<Geodetic> geodetic;
};

/// The batch as seen by one observer at one instant. NaN where status is not ok.
struct BatchSky {
    std::vector<Sgp4Status> status;
    std::vector<double> azimuth_rad;
    std::vector<double> elevation_rad;
    std::vector<double> range_km;
    std::vector<double> range_rate_km_s;
    std::vector<bool> sunlit; ///< Sun-centre criterion (sun.hpp); false where status is not ok
};

class PropagatorBatch {
public:
    explicit PropagatorBatch(std::vector<Sgp4Propagator> propagators);

    [[nodiscard]] std::size_t size() const noexcept { return propagators_.size(); }

    /// @throws InvalidArgumentError for implausible Earth orientation values.
    [[nodiscard]] BatchPositions positions_at(UtcTime t_utc, const FrameOptions& options = {}) const;

    /// Look angles and illumination of every satellite from `observer` at `t_utc`. The Sun is
    /// computed once for the instant.
    [[nodiscard]] BatchSky sky_at(const Observer& observer, UtcTime t_utc,
                                  const FrameOptions& options = {}) const;

private:
    std::vector<Sgp4Propagator> propagators_;
};

} // namespace astrovision
