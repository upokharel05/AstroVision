// SGP4 propagation, wrapping the reference implementation of
//   Vallado, D. A., Crawford, P., Hujsak, R., Kelso, T. S., "Revisiting Spacetrack Report #3",
//   AIAA 2006-6753 (2006). https://celestrak.org/publications/AIAA/2006-6753/
// vendored unmodified in engine/third_party/vallado_sgp4 (see PROVENANCE.md, LICENSE.txt).

#include <astrovision/constants.hpp>
#include <astrovision/error.hpp>
#include <astrovision/sgp4.hpp>

#include <SGP4.h>

#include <cmath>
#include <limits>
#include <string>

namespace astrovision {

namespace detail {
struct Sgp4Record {
    MeanElements elements;
    Sgp4Options options;
    elsetrec satrec{}; // initialised by sgp4init; never mutated afterwards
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
