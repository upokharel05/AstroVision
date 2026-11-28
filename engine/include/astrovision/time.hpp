#pragma once
/// @file time.hpp
/// Time representations and conversions.
///
/// External time is UTC, carried as `std::chrono::sys_time` (a POSIX-style UTC count that does
/// not represent leap seconds; an instant inside a leap second cannot be expressed, which is
/// acceptable for SGP4-class accuracy).
///
/// Internally a two-part Julian date is used. A single double holding JD ≈ 2.46e6 has a
/// spacing of 2^-31 day ≈ 40 µs, and differences of nearby JDs lose further precision.
/// Splitting into a whole part (JD at 0h, always ending in .5) and a day fraction in [0, 1)
/// keeps sub-microsecond resolution. This matches Vallado's SGP4 (`jdsatepoch` + `jdsatepochF`).

#include <chrono>
#include <cstdint>

namespace astrovision {

/// UTC instant with nanosecond resolution.
using UtcTime = std::chrono::sys_time<std::chrono::nanoseconds>;

/// Two-part Julian date.
struct JulianDate {
    double whole{0.0};    ///< Julian date at 0h of the calendar day (ends in .5)
    double fraction{0.0}; ///< Fraction of the day since `whole`, in [0, 1)

    /// Single-double value. Convenient, but has only about 40 µs resolution.
    [[nodiscard]] constexpr double value() const { return whole + fraction; }

    /// Days elapsed from `earlier` to this date, computed part by part to keep precision.
    [[nodiscard]] constexpr double days_since(const JulianDate& earlier) const {
        return (whole - earlier.whole) + (fraction - earlier.fraction);
    }

    friend constexpr bool operator==(const JulianDate&, const JulianDate&) = default;
};

/// Converts a UTC instant to a two-part Julian date. Exact for every Gregorian date that
/// `std::chrono` can represent.
[[nodiscard]] JulianDate to_julian_date(UtcTime t);

/// Converts calendar components (UTC) to a two-part Julian date.
/// @throws InvalidArgumentError if a component is out of range or not finite
///         (seconds must be in [0, 60)).
[[nodiscard]] JulianDate to_julian_date(int year, int month, int day, int hour = 0,
                                        int minute = 0, double second = 0.0);

/// Converts a two-part Julian date back to a UTC instant, rounded to the nearest nanosecond.
/// @throws InvalidArgumentError if either part is not finite.
[[nodiscard]] UtcTime to_utc(const JulianDate& jd);

/// Julian centuries elapsed since J2000.0 (JD 2451545.0) on the same time scale as `jd`.
[[nodiscard]] double julian_centuries_since_j2000(const JulianDate& jd);

/// Greenwich Mean Sidereal Time, IAU-1982 model (Vallado eq. 3-45; `gstime` in SGP4):
///
///   θ_GMST [s] = 67310.54841 + (876600·3600 + 8640184.812866)·T + 0.093104·T² − 6.2e-6·T³
///
/// where T is Julian centuries of UT1 since J2000.0. The result is converted to an angle
/// (1 s of time = 15″ = 1/240 °) and reduced to [0, 2π).
///
/// This is the rotation SGP4's TEME frame uses relative to the pseudo-Earth-fixed frame
/// (TEME → PEF is rot3(θ_GMST)).
///
/// @param jd_ut1 Julian date on the UT1 scale. Passing UTC introduces at most 0.9 s of error,
///               about 13.5″ of rotation.
/// @return GMST angle in radians, in [0, 2π).
[[nodiscard]] double gmst_iau82(const JulianDate& jd_ut1);

} // namespace astrovision
