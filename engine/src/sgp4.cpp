// SGP4 propagation, wrapping the reference implementation of
//   Vallado, D. A., Crawford, P., Hujsak, R., Kelso, T. S., "Revisiting Spacetrack Report #3",
//   AIAA 2006-6753 (2006). https://celestrak.org/publications/AIAA/2006-6753/
// vendored unmodified in engine/third_party/vallado_sgp4 (see PROVENANCE.md, LICENSE.txt).

#include <astrovision/constants.hpp>
#include <astrovision/error.hpp>
#include <astrovision/sgp4.hpp>

#include <SGP4.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>
#include <optional>
#include <string>

namespace astrovision {

namespace detail {

/// How far from the epoch one direction (forward or backward) has been scanned for the first
/// SGP4 failure, and the failure if one was found.
struct FailureScan {
    double scanned_min{0.0};
    bool failed{false};
    double failure_min{0.0};
    Sgp4Status status{Sgp4Status::ok};
};

struct Sgp4Record {
    MeanElements elements;
    Sgp4Options options;
    elsetrec satrec{}; // initialised by sgp4init; never mutated afterwards
    // Decay guard: a lazily extended scan, shared by all copies of the propagator.
    mutable std::mutex scan_mutex;
    mutable FailureScan forward;
    mutable FailureScan backward;
};

} // namespace detail

namespace {

/// JD of the SGP4 epoch origin, 1949-12-31 00:00 UT ("0 Jan 1950").
constexpr double kJdSgp4EpochOrigin = 2433281.5;

gravconsttype to_vallado(Sgp4Gravity g) {
    switch (g) {
    case Sgp4Gravity::wgs72:
        return ::wgs72;
    case Sgp4Gravity::wgs72_old:
        return ::wgs72old;
    case Sgp4Gravity::wgs84:
        return ::wgs84;
    }
    return ::wgs72;
}

char to_vallado(Sgp4Mode m) { return m == Sgp4Mode::afspc ? 'a' : 'i'; }

Sgp4Status to_status(int code) {
    switch (code) {
    case 0:
        return Sgp4Status::ok;
    case 1:
        return Sgp4Status::mean_eccentricity_out_of_range;
    case 2:
        return Sgp4Status::mean_motion_non_positive;
    case 3:
        return Sgp4Status::perturbed_eccentricity_out_of_range;
    case 4:
        return Sgp4Status::semi_latus_rectum_negative;
    case 6:
        return Sgp4Status::decayed;
    default:
        // Code 5 is retired in this version of the reference; anything else is a bug.
        throw Error("unexpected SGP4 error code " + std::to_string(code));
    }
}

Sgp4Sample run(elsetrec& satrec, double tsince_min) {
    double r[3];
    double v[3];
    SGP4Funcs::sgp4(satrec, tsince_min, r, v);
    Sgp4Sample sample;
    sample.status = to_status(satrec.error);
    if (sample.ok()) {
        sample.state = {{r[0], r[1], r[2]}, {v[0], v[1], v[2]}};
    } else {
        constexpr double nan = std::numeric_limits<double>::quiet_NaN();
        sample.state = {{nan, nan, nan}, {nan, nan, nan}};
    }
    return sample;
}

/// A raw SGP4 failure at a given time since epoch [min] (magnitude along the scan direction).
struct Failure {
    double minutes;
    Sgp4Status status;
};

/// Raw SGP4 on a private copy of the initialised record, valid for any evaluation order.
Sgp4Sample probe(const elsetrec& initialised, double tsince_min) {
    elsetrec satrec = initialised;
    return run(satrec, tsince_min);
}

/// Evaluates SGP4 at the perigee passage within [start, start + span] (minutes from epoch,
/// measured along `direction`) and returns the failure SGP4 reports there, if any.
///
/// The perigee is found as the minimum of |r|: 64 samples, then golden-section refinement
/// around the smallest one to 1e-3 min (0.06 s). Any sample that fails on the way is itself
/// a raw SGP4 failure and is returned immediately.
std::optional<Failure> failure_at_perigee(const elsetrec& initialised, double direction,
                                          double start, double span) {
    constexpr int kSamples = 64;
    double best_t = start;
    double best_r = std::numeric_limits<double>::infinity();
    const auto radius_at = [&](double t, std::optional<Failure>& failed) {
        const Sgp4Sample s = probe(initialised, direction * t);
        if (!s.ok()) {
            failed = Failure{t, s.status};
            return 0.0;
        }
        return norm(s.state.position_km);
    };
    for (int i = 0; i <= kSamples; ++i) {
        const double t = start + span * static_cast<double>(i) / kSamples;
        std::optional<Failure> failed;
        const double r = radius_at(t, failed);
        if (failed) {
            return failed;
        }
        if (r < best_r) {
            best_r = r;
            best_t = t;
        }
    }
    const double h = span / kSamples;
    double a = std::max(start, best_t - h);
    double b = std::min(start + span, best_t + h);
    constexpr double kInvPhi = 0.6180339887498949;
    double c = b - kInvPhi * (b - a);
    double d = a + kInvPhi * (b - a);
    std::optional<Failure> failed;
    double rc = radius_at(c, failed);
    if (failed) {
        return failed;
    }
    double rd = radius_at(d, failed);
    if (failed) {
        return failed;
    }
    while (b - a > 1e-3) {
        if (rc < rd) {
            b = d;
            d = c;
            rd = rc;
            c = b - kInvPhi * (b - a);
            rc = radius_at(c, failed);
        } else {
            a = c;
            c = d;
            rc = rd;
            d = a + kInvPhi * (b - a);
            rd = radius_at(d, failed);
        }
        if (failed) {
            return failed;
        }
    }
    const double t_perigee = 0.5 * (a + b);
    const Sgp4Sample at_perigee = probe(initialised, direction * t_perigee);
    if (!at_perigee.ok()) {
        return Failure{t_perigee, at_perigee.status};
    }
    return std::nullopt;
}

} // namespace

std::string_view to_string(Sgp4Status status) {
    switch (status) {
    case Sgp4Status::ok:
        return "ok";
    case Sgp4Status::mean_eccentricity_out_of_range:
        return "mean eccentricity out of range";
    case Sgp4Status::mean_motion_non_positive:
        return "mean motion not positive";
    case Sgp4Status::perturbed_eccentricity_out_of_range:
        return "perturbed eccentricity out of range";
    case Sgp4Status::semi_latus_rectum_negative:
        return "semi-latus rectum negative";
    case Sgp4Status::decayed:
        return "satellite decayed";
    }
    return "unknown";
}

Sgp4InitInputs to_sgp4_init_inputs(const MeanElements& el) {
    // Identical expressions to twoline2rv (SGP4.cpp), so results are bit-identical.
    // Vallado's `pi` macro (3.14159265358979323846) is the same double as std::numbers::pi.
    const double deg2rad = kPi / 180.0;
    const double xpdotp = 1440.0 / (2.0 * kPi); // rev/day → rad/min divisor, 229.18311805...

    Sgp4InitInputs in{};
    // Days since 0 Jan 1950. Same expression as twoline2rv: (jdsatepoch + jdsatepochF) − origin.
    in.epoch_days_since_1950 = (el.epoch.whole + el.epoch.fraction) - kJdSgp4EpochOrigin;
    in.bstar = el.bstar;
    in.ndot = el.mean_motion_dot / (xpdotp * 1440.0);
    in.nddot = el.mean_motion_ddot / (xpdotp * 1440.0 * 1440);
    in.ecco = el.eccentricity;
    in.argpo = el.arg_perigee_deg * deg2rad;
    in.inclo = el.inclination_deg * deg2rad;
    in.mo = el.mean_anomaly_deg * deg2rad;
    in.no_kozai = el.mean_motion_rev_per_day / xpdotp;
    in.nodeo = el.raan_deg * deg2rad;
    return in;
}

Sgp4Propagator::Sgp4Propagator(const MeanElements& elements, const Sgp4Options& options) {
    validate(elements);
    auto record = std::make_shared<detail::Sgp4Record>();
    record->elements = elements;
    record->options = options;

    const Sgp4InitInputs in = to_sgp4_init_inputs(elements);
    // satnum is used by the reference only for printing; pass at most 5 characters.
    std::string satn = std::to_string(elements.catalog_number % 100000u);
    // sgp4init always returns true; failures at epoch are reported through satrec.error.
    SGP4Funcs::sgp4init(to_vallado(options.gravity), to_vallado(options.mode), satn.c_str(),
                        in.epoch_days_since_1950, in.bstar, in.ndot, in.nddot, in.ecco,
                        in.argpo, in.inclo, in.mo, in.no_kozai, in.nodeo, record->satrec);
    if (record->satrec.error != 0) {
        throw InvalidElementsError(
            "SGP4 initialisation failed at epoch for catalogue number " +
            std::to_string(elements.catalog_number) + ": " +
            std::string(to_string(to_status(record->satrec.error))));
    }
    record_ = std::move(record);
}

Sgp4Sample Sgp4Propagator::propagate(double minutes_since_epoch) const {
    if (!std::isfinite(minutes_since_epoch)) {
        throw InvalidArgumentError("propagation time must be finite");
    }
    elsetrec satrec = record_->satrec; // private copy: sgp4() mutates integrator state
    return run(satrec, minutes_since_epoch);
}

Sgp4Sample Sgp4Propagator::propagate(UtcTime t) const {
    return propagate(minutes_since_epoch(t));
}

std::vector<Sgp4Sample> Sgp4Propagator::propagate(std::span<const double> minutes) const {
    for (const double m : minutes) {
        if (!std::isfinite(m)) {
            throw InvalidArgumentError("propagation times must be finite");
        }
    }
    std::vector<Sgp4Sample> out;
    out.reserve(minutes.size());
    elsetrec satrec = record_->satrec;
    for (const double m : minutes) {
        out.push_back(run(satrec, m));
    }
    return out;
}

double Sgp4Propagator::minutes_since_epoch(UtcTime t) const {
    return to_julian_date(t).days_since(record_->elements.epoch) * kMinutesPerDay;
}

const MeanElements& Sgp4Propagator::elements() const noexcept { return record_->elements; }

const Sgp4Options& Sgp4Propagator::options() const noexcept { return record_->options; }

double Sgp4Propagator::failure_scan_step_min() const noexcept {
    // An eighth of the orbit. The decay test uses the slowly varying mean perigee radius, so
    // it does not have to land on a perigee passage, and the scan cost stays proportional to
    // the number of orbits (≈11.6 min for the ISS, 729 min for a 4-day orbit).
    const double period = kTwoPi / record_->satrec.no_unkozai;
    return std::max(period / 8.0, 0.5);
}

Sgp4Sample Sgp4Propagator::propagate_checked(double minutes_since_epoch) const {
    if (!std::isfinite(minutes_since_epoch)) {
        throw InvalidArgumentError("propagation time must be finite");
    }
    const double target = std::fabs(minutes_since_epoch);
    const double direction = minutes_since_epoch < 0.0 ? -1.0 : 1.0;
    {
        std::lock_guard lock(record_->scan_mutex);
        detail::FailureScan& scan = direction > 0.0 ? record_->forward : record_->backward;
        if (!scan.failed && target > scan.scanned_min) {
            // Continue the scan from where it stopped, on one private record, so a
            // deep-space integrator also advances incrementally.
            elsetrec satrec = record_->satrec;
            const double step = failure_scan_step_min();
            const double period = kTwoPi / record_->satrec.no_unkozai;
            double x = scan.scanned_min;
            while (x < target) {
                x = std::min(x + step, target);
                const Sgp4Sample probe = run(satrec, direction * x);
                std::optional<Failure> failure;
                if (!probe.ok()) {
                    failure = Failure{x, probe.status};
                } else if (satrec.am * (1.0 - satrec.em) < 1.0) {
                    // The singly averaged mean perigee radius am·(1 − em), which sgp4()
                    // leaves in the record, is below 1 Earth radius, so the next perigee
                    // passage may take the orbit below the surface. On an eccentric orbit that
                    // dip lasts only minutes, which a coarse sample would miss, so evaluate
                    // SGP4 at the perigee passage itself.
                    failure = failure_at_perigee(record_->satrec, direction, x, period);
                }
                if (failure) {
                    scan.failed = true;
                    scan.failure_min = failure->minutes;
                    scan.status = failure->status;
                    break;
                }
            }
            scan.scanned_min = std::max(scan.scanned_min, x);
        }
        if (scan.failed && target >= scan.failure_min) {
            constexpr double nan = std::numeric_limits<double>::quiet_NaN();
            return Sgp4Sample{scan.status, {{nan, nan, nan}, {nan, nan, nan}}};
        }
    }
    return propagate(minutes_since_epoch);
}

Sgp4Sample Sgp4Propagator::propagate_checked(UtcTime t) const {
    return propagate_checked(minutes_since_epoch(t));
}

MeanOrbit Sgp4Propagator::mean_orbit() const noexcept {
    const elsetrec& s = record_->satrec;
    // sgp4init sets a = (no_unkozai·tumin)^(−2/3) [ER] and alta/altp = a(1 ± e) − 1 [ER].
    return MeanOrbit{
        s.no_unkozai,
        kTwoPi / s.no_unkozai,
        s.a * s.radiusearthkm,
        s.altp * s.radiusearthkm,
        s.alta * s.radiusearthkm,
        s.method == 'd',
    };
}

} // namespace astrovision
