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

class PropagatorBatch {
public:
    explicit PropagatorBatch(std::vector<Sgp4Propagator> propagators);

    [[nodiscard]] std::size_t size() const noexcept { return propagators_.size(); }

    /// @throws InvalidArgumentError for implausible Earth orientation values.
    [[nodiscard]] BatchPositions positions_at(UtcTime t_utc, const FrameOptions& options = {}) const;

private:
    std::vector<Sgp4Propagator> propagators_;
};

} // namespace astrovision
