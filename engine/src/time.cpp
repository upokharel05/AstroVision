#include <astrovision/constants.hpp>
#include <astrovision/error.hpp>
#include <astrovision/time.hpp>

#include <cmath>
#include <limits>
#include <string>

namespace astrovision {

namespace {

using std::chrono::days;
using std::chrono::nanoseconds;

constexpr double kNanosecondsPerDay = kSecondsPerDay * 1e9;

/// Reduces an angle to [0, 2π).
double wrap_two_pi(double angle) {
    double a = std::fmod(angle, kTwoPi);
    if (a < 0.0) {
        a += kTwoPi;
    }
    // Adding 2π to a tiny negative value can round to exactly 2π.
    return a >= kTwoPi ? 0.0 : a;
}

} // namespace

JulianDate to_julian_date(UtcTime t) {
    // Split into the calendar day (floor, correct for times before 1970) and the time of day.
    const auto day = std::chrono::floor<days>(t);
    const nanoseconds time_of_day = t - day;

    // Day counts are small integers, so they are exactly representable. time_of_day is below
    // 8.64e13 ns < 2^53, so the conversion is exact and the division rounds correctly
    // (resolution ~1e-16 day ≈ 10 ps).
    return JulianDate{
        static_cast<double>(day.time_since_epoch().count()) + kJdUnixEpoch,
        static_cast<double>(time_of_day.count()) / kNanosecondsPerDay,
    };
}

JulianDate to_julian_date(int year, int month, int day, int hour, int minute, double second) {
    using namespace std::chrono;

    if (month < 1 || month > 12 || day < 1 || day > 31) {
        throw InvalidArgumentError("invalid calendar date: month=" + std::to_string(month) +
                                   " day=" + std::to_string(day));
    }
    const year_month_day ymd{std::chrono::year{year},
                             std::chrono::month{static_cast<unsigned>(month)},
                             std::chrono::day{static_cast<unsigned>(day)}};
    if (!ymd.ok()) {
        throw InvalidArgumentError("invalid calendar date: " + std::to_string(year) + "-" +
                                   std::to_string(month) + "-" + std::to_string(day));
    }
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) {
        throw InvalidArgumentError("invalid time of day: hour=" + std::to_string(hour) +
                                   " minute=" + std::to_string(minute));
    }
    if (!std::isfinite(second) || second < 0.0 || second >= 60.0) {
        throw InvalidArgumentError("seconds must be finite and in [0, 60)");
    }

    const auto days_since_unix = sys_days{ymd}.time_since_epoch().count();
    const double seconds_of_day = hour * 3600.0 + minute * 60.0 + second;
    return JulianDate{static_cast<double>(days_since_unix) + kJdUnixEpoch,
                      seconds_of_day / kSecondsPerDay};
}

UtcTime to_utc(const JulianDate& jd) {
    if (!std::isfinite(jd.whole) || !std::isfinite(jd.fraction)) {
        throw InvalidArgumentError("Julian date parts must be finite");
    }

    // Normalise without assuming `whole` ends in .5 or that `fraction` lies in [0, 1).
    const double days_from_unix = jd.whole - kJdUnixEpoch;
    const double int_days = std::floor(days_from_unix);
    double frac = (days_from_unix - int_days) + jd.fraction;
    const double carry = std::floor(frac);
    frac -= carry;
    const double total_days = int_days + carry;

    // int64 nanoseconds cover about ±292 years around 1970.
    constexpr double kMaxDays =
        static_cast<double>(std::numeric_limits<std::int64_t>::max()) / kNanosecondsPerDay - 1.0;
    if (std::abs(total_days) > kMaxDays) {
        throw InvalidArgumentError("Julian date outside the representable UTC range (~1678-2262)");
    }

    const auto whole_days = std::chrono::days{static_cast<std::int64_t>(total_days)};
    const auto ns = nanoseconds{std::llround(frac * kNanosecondsPerDay)};
    return UtcTime{std::chrono::duration_cast<nanoseconds>(whole_days) + ns};
}

double julian_centuries_since_j2000(const JulianDate& jd) {
    // Subtract the large whole parts first so no precision is lost.
    return ((jd.whole - kJdJ2000) + jd.fraction) / kDaysPerJulianCentury;
}

double gmst_iau82(const JulianDate& jd_ut1) {
    const double t = julian_centuries_since_j2000(jd_ut1);

    // Vallado eq. 3-45:
    //   θ[s] = 67310.54841 + (876600·3600 + 8640184.812866)·T + 0.093104·T² − 6.2e-6·T³.
    // The term 876600·3600·T equals 86400·D seconds, with D the days since J2000, i.e. whole
    // days plus 86400·frac(D); whole days vanish modulo one sidereal revolution of 86400 s.
    // Evaluating it directly would put ~1.3e9 s into a double (ulp 2.4e-7 s ≈ 1.7e-11 rad),
    // so we use frac(D) instead. From the split date, D = (whole − 2451545) + fraction, and
    // frac(D) is computed from the parts exactly.
    const double d_whole = jd_ut1.whole - kJdJ2000; // exact: small (half-)integer
    double day_fraction = std::fmod(std::fmod(d_whole, 1.0) + jd_ut1.fraction, 1.0);
    if (day_fraction < 0.0) {
        day_fraction += 1.0;
    }
    const double seconds = 67310.54841 + kSecondsPerDay * day_fraction + 8640184.812866 * t +
                           0.093104 * t * t - 6.2e-6 * t * t * t;

    // 1 s of sidereal time = 360°/86400 = 1/240 degree.
    return wrap_two_pi(seconds / 240.0 * kDegToRad);
}

} // namespace astrovision
