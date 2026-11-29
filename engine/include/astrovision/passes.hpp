#pragma once
/// @file passes.hpp
/// Satellite pass prediction and optical visibility for a ground observer.
///
/// A pass is an interval during which the satellite's geometric elevation exceeds
/// `min_elevation`. Let f(t) = elevation(t) − min_elevation, evaluated with checked SGP4
/// (a decay is permanent) → ITRF → topocentric:
///
///  1. Sample f on a grid of step h = clamp(period/100, 10 s, 60 s).
///  2. Refine *every* local maximum of the samples with golden-section search. A pass
///     shorter than h (a grazing pass) has no positive sample; this catches it anyway.
///  3. Around each maximum with f > 0, bracket the rise and set with the grid and bisect
///     to 1 ms. The culmination is the refined maximum. Passes that share a rise are merged
///     (a pass with two local maxima).
///  4. A pass already in progress at the window start, or still running at its end, is
///     clipped and flagged.
///  5. If SGP4 fails (e.g. decay), the search stops there and reports the status.
///
/// Optical visibility within a pass is sampled every `visibility_step_s`: visible when the
/// satellite is sunlit (Sun-centre criterion, sun.hpp) and the Sun's elevation at the
/// observer is below `twilight_sun_elevation` (default −6°, the end of civil twilight).
///
/// Elevations are geometric: no atmospheric refraction (≈0.57° at the horizon).

#include <astrovision/frames.hpp>
#include <astrovision/sgp4.hpp>
#include <astrovision/topocentric.hpp>

#include <optional>
#include <vector>

namespace astrovision {

struct PassOptions {
    double min_elevation_rad{0.0};
    double twilight_sun_elevation_rad{-6.0 * 3.14159265358979323846 / 180.0};
    double visibility_step_s{10.0};
    FrameOptions frame{};
};

struct PassPoint {
    UtcTime time;
    double azimuth_rad;
    double elevation_rad;
    double range_km;
};

struct Pass {
    PassPoint rise;
    PassPoint culmination; ///< maximum elevation within the (clipped) pass
    PassPoint set;
    bool starts_before_window{false}; ///< already above min elevation at the window start
    bool ends_after_window{false};    ///< still above at the window end (or SGP4 stopped)
    bool visible{false};              ///< any sampled instant optically visible
    std::optional<UtcTime> visible_from;
    std::optional<UtcTime> visible_until;
    bool sunlit_at_culmination{false};
};

struct PassSearch {
    std::vector<Pass> passes;
    Sgp4Status status{Sgp4Status::ok};  ///< ok, or the SGP4 failure that ended the search
    std::optional<UtcTime> stopped_at;  ///< when that failure was found
    double step_s{0.0};                 ///< coarse grid step used
};

/// Predicts passes over [start, end].
/// @throws InvalidArgumentError if end <= start, the window exceeds 31 days, or options are
///         out of range (|min_elevation| > 90°, visibility step outside [1, 600] s).
[[nodiscard]] PassSearch find_passes(const Sgp4Propagator& propagator, const Observer& observer,
                                     UtcTime start, UtcTime end, const PassOptions& options = {});

/// The Sun as seen by the observer at `t` (azimuth/elevation; range in km).
[[nodiscard]] LookAngles sun_look_angles(const Observer& observer, UtcTime t,
                                         const FrameOptions& frame = {});

} // namespace astrovision
