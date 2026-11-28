#pragma once
/// @file elements.hpp
/// Format-neutral General Perturbations (GP) mean elements.
///
/// These are SGP4 *mean* elements: averaged quantities fitted by the producer (18th SDS)
/// that only make sense when propagated with SGP4 using WGS-72 constants. They are not
/// osculating Keplerian elements and must not be converted to a state vector with the
/// two-body formulas.
///
/// Values are stored in the units the TLE and CCSDS OMM formats publish. Conversion to
/// SGP4's internal units happens in sgp4.cpp, in one place.

#include <astrovision/time.hpp>

#include <cstdint>
#include <string>

namespace astrovision {

struct MeanElements {
    /// NORAD catalogue number. TLEs support up to 339999 with Alpha-5; OMM supports up to 9 digits.
    std::uint32_t catalog_number{0};
    /// COSPAR international designator as published (e.g. "98067A"); may be empty.
    std::string international_designator;
    /// Security classification: 'U' unclassified, 'C' classified, 'S' secret.
    char classification{'U'};

    /// Element set epoch (UTC).
    JulianDate epoch{};

    /// Kozai mean motion n [rev/day].
    double mean_motion_rev_per_day{0.0};
    /// Mean eccentricity e, in [0, 1).
    double eccentricity{0.0};
    /// Mean inclination i [deg], in [0, 180].
    double inclination_deg{0.0};
    /// Mean right ascension of the ascending node Ω [deg].
    double raan_deg{0.0};
    /// Mean argument of perigee ω [deg].
    double arg_perigee_deg{0.0};
    /// Mean anomaly M [deg].
    double mean_anomaly_deg{0.0};
    /// SGP4 drag term B* [1/Earth radii].
    double bstar{0.0};
    /// First derivative of mean motion divided by 2, ṅ/2 [rev/day²], as published.
    /// Not used by SGP4 (only by the obsolete SGP model); kept for completeness.
    double mean_motion_dot{0.0};
    /// Second derivative of mean motion divided by 6, n̈/6 [rev/day³], as published.
    /// Not used by SGP4.
    double mean_motion_ddot{0.0};

    /// Ephemeris type (0 = SGP4 for published GP data).
    int ephemeris_type{0};
    /// Element set number.
    int element_set_number{0};
    /// Revolution number at epoch.
    std::int64_t revolution_number{0};
};

/// Checks that the elements lie in the domain SGP4 accepts: finite values, mean motion > 0,
/// eccentricity in [0, 1), inclination in [0, 180] deg, angles in [0, 360] deg.
/// @throws InvalidElementsError naming the first offending field.
void validate(const MeanElements& elements);

} // namespace astrovision
