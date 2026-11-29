#pragma once
/// @file sgp4.hpp
/// SGP4/SDP4 propagation of GP mean elements.
///
/// Implementation: the reference C++ SGP4 of Vallado, Crawford, Hujsak & Kelso,
/// "Revisiting Spacetrack Report #3", AIAA 2006-6753 (2006), vendored unmodified in
/// engine/third_party/vallado_sgp4 (see PROVENANCE.md and LICENSE.txt there).
/// Main page: https://celestrak.org/publications/AIAA/2006-6753/
///
/// Output frame: TEME (True Equator, Mean Equinox of date), the quasi-inertial frame SGP4 is
/// defined in. Convert to Earth-fixed coordinates with the frames module before computing
/// latitude/longitude or look angles.
///
/// Every result is a *calculated* state from public mean elements, not telemetry.

#include <astrovision/elements.hpp>
#include <astrovision/time.hpp>
#include <astrovision/vec3.hpp>

#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace astrovision {

/// Gravity constants inside SGP4. GP elements are fitted with WGS-72, so use WGS-72 unless
/// reproducing a legacy computation. These choices affect SGP4 only, never geodesy.
enum class Sgp4Gravity : std::uint8_t {
    wgs72,     ///< WGS-72 (default; what GP elements are fitted with)
    wgs72_old, ///< WGS-72 with the legacy xke value of STR#3
    wgs84,     ///< WGS-84 (not recommended for GP elements)
};

/// SGP4 operation mode (Vallado et al. 2006, §"Operation Mode").
enum class Sgp4Mode : std::uint8_t {
    afspc,    ///< 'a': reproduce AFSPC behaviour (node wrapping in deep-space periodics)
    improved, ///< 'i': the paper's "improved" mode (smoother deep-space node handling)
};

struct Sgp4Options {
    Sgp4Gravity gravity{Sgp4Gravity::wgs72};
    /// AFSPC mode by default: the elements were produced by AFSPC's implementation.
    Sgp4Mode mode{Sgp4Mode::afspc};
};

/// Outcome of a propagation, matching the reference implementation's error codes.
enum class Sgp4Status : std::uint8_t {
    ok = 0,
    mean_eccentricity_out_of_range = 1,      ///< mean e >= 1 or e < -0.001
    mean_motion_non_positive = 2,            ///< mean motion <= 0 (drag-driven)
    perturbed_eccentricity_out_of_range = 3, ///< lunisolar-perturbed e outside [0, 1]
    semi_latus_rectum_negative = 4,          ///< p < 0
    decayed = 6,                             ///< orbit radius below 1 Earth radius
};

[[nodiscard]] std::string_view to_string(Sgp4Status status);

/// Position and velocity in TEME.
struct TemeState {
    Vec3 position_km;
    Vec3 velocity_km_s;
};

/// One propagation result. `state` holds NaNs unless `status == Sgp4Status::ok`.
struct Sgp4Sample {
    Sgp4Status status{Sgp4Status::ok};
    TemeState state{};

    [[nodiscard]] bool ok() const { return status == Sgp4Status::ok; }
};

/// The values handed to `sgp4init`, in SGP4's internal units. Exposed so the unit conversions
/// can be verified against the reference `twoline2rv` field by field.
struct Sgp4InitInputs {
    double epoch_days_since_1950; ///< days since 1949-12-31 0h UTC
    double bstar;                 ///< [1/ER]
    double ndot;                  ///< [rad/min²]
    double nddot;                 ///< [rad/min³]
    double ecco;
    double argpo; ///< [rad]
    double inclo; ///< [rad]
    double mo;    ///< [rad]
    double no_kozai; ///< [rad/min]
    double nodeo; ///< [rad]
};

/// Converts published elements to `sgp4init` inputs, exactly as `twoline2rv` does.
[[nodiscard]] Sgp4InitInputs to_sgp4_init_inputs(const MeanElements& elements);

/// Mean-orbit quantities as SGP4 itself derives them during initialisation.
struct MeanOrbit {
    /// Brouwer (un-Kozai'd) mean motion n̄ [rad/min], recovered from the published Kozai n.
    double mean_motion_brouwer_rad_min;
    /// Anomalistic period 2π/n̄ [min].
    double period_min;
    /// Mean semi-major axis ā = (n̄·t_u)^(−2/3) [km], with WGS-72 constants.
    double semi_major_axis_km;
    /// ā(1 − e) − R and ā(1 + e) − R [km], measured from the WGS-72 equatorial radius
    /// R = 6378.135 km (a sphere), as SGP4 defines them. These are not geodetic heights.
    double perigee_altitude_km;
    double apogee_altitude_km;
    /// True if SGP4 selected its deep-space (SDP4) branch: period ≥ 225 min.
    bool deep_space;
};

namespace detail {
struct Sgp4Record; // wraps Vallado's elsetrec; defined in sgp4.cpp
}

/// An initialised SGP4 propagator for one element set.
///
/// Immutable and safe to share between threads: each call propagates a private copy of the
/// initialised satellite record. This matters because the reference `sgp4()` caches its
/// deep-space resonance integrator state inside the record. The copy costs about 1.5 KB.
class Sgp4Propagator {
public:
    /// @throws InvalidElementsError if the elements are invalid or SGP4 fails at epoch.
    explicit Sgp4Propagator(const MeanElements& elements, const Sgp4Options& options = {});

    /// Propagates to `minutes_since_epoch` (may be negative).
    [[nodiscard]] Sgp4Sample propagate(double minutes_since_epoch) const;

    /// Propagates to a UTC instant.
    [[nodiscard]] Sgp4Sample propagate(UtcTime t) const;

    /// Propagates to many times, in the order given, reusing one record so the deep-space
    /// integrator can continue from the previous step. Results are identical to calling
    /// propagate() for each time individually (verified in the tests).
    [[nodiscard]] std::vector<Sgp4Sample> propagate(std::span<const double> minutes_since_epoch) const;

    /// Propagation under the reference driver's rule that **an SGP4 failure is permanent**.
    ///
    /// Raw SGP4 is not monotonic in failure: after a high-drag orbit "decays" (radius below
    /// 1 Earth radius), the drag polynomials keep evolving and later times can report ok
    /// again, with meaningless positions (e.g. SGP4-VER case 28872: decayed at 54 min, "ok"
    /// at 120 min). The verification driver avoids this by stopping at the first error; this
    /// method enforces the same rule for single evaluations.
    ///
    /// It scans from the epoch toward `t` with step failure_scan_step_min() (period/8) and
    /// remembers the first failure in each direction. A failure is always one that raw SGP4
    /// itself reports, so the guard never declares failure earlier than SGP4 does:
    ///   * any coarse sample where SGP4 returns an error;
    ///   * when the singly averaged mean perigee radius am·(1 − em) is below 1 Earth radius,
    ///     SGP4 evaluated at the next perigee passage (the |r| minimum, located by sampling
    ///     and golden-section search). This catches eccentric orbits, whose radius dips below
    ///     the surface only for minutes around perigee, which a coarse sample would miss.
    /// A time at or beyond the first failure reports it; earlier times return raw SGP4
    /// results unchanged. The scan is incremental, cached and thread-safe.
    ///
    /// Even the verification set shows why this matters: case 20413b's reference rows at
    /// 1.844e6 min come after raw SGP4 has already reported decay at 1.506e6 min (lunisolar
    /// perturbations lower the perigee of that e = 0.79 orbit below the surface). The driver
    /// never sampled it. Those rows reproduce the numerics but are not physical positions.
    [[nodiscard]] Sgp4Sample propagate_checked(double minutes_since_epoch) const;
    [[nodiscard]] Sgp4Sample propagate_checked(UtcTime t) const;

    /// Scan step used by propagate_checked() [min].
    [[nodiscard]] double failure_scan_step_min() const noexcept;

    /// Minutes from the element epoch to `t`, computed from two-part Julian dates.
    [[nodiscard]] double minutes_since_epoch(UtcTime t) const;

    [[nodiscard]] const MeanElements& elements() const noexcept;
    [[nodiscard]] const Sgp4Options& options() const noexcept;

    /// Mean-orbit quantities from SGP4's initialised record (see MeanOrbit).
    [[nodiscard]] MeanOrbit mean_orbit() const noexcept;

private:
    std::shared_ptr<const detail::Sgp4Record> record_;
};

} // namespace astrovision
