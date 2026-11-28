#include <astrovision/constants.hpp>
#include <astrovision/error.hpp>
#include <astrovision/time.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>

using namespace astrovision;
using namespace std::chrono;

namespace {
// One nanosecond, expressed in days.
constexpr double kNanosecondInDays = 1e-9 / kSecondsPerDay;

UtcTime utc(int y, unsigned m, unsigned d, int h = 0, int mi = 0, int s = 0, long long ns = 0) {
    return sys_days{year{y} / month{m} / day{d}} + hours{h} + minutes{mi} + seconds{s} +
           nanoseconds{ns};
}
} // namespace

TEST(JulianDate, UnixEpoch) {
    const JulianDate jd = to_julian_date(utc(1970, 1, 1));
    EXPECT_DOUBLE_EQ(jd.whole, 2440587.5);
    EXPECT_DOUBLE_EQ(jd.fraction, 0.0);
}

TEST(JulianDate, J2000EpochIsNoonOnFirstJanuary2000) {
    const JulianDate jd = to_julian_date(utc(2000, 1, 1, 12));
    EXPECT_DOUBLE_EQ(jd.whole, 2451544.5);
    EXPECT_DOUBLE_EQ(jd.fraction, 0.5);
    EXPECT_DOUBLE_EQ(jd.value(), kJdJ2000);
}

// Vallado, Fundamentals of Astrodynamics and Applications, Example 3-4:
// 1996-10-26 14:20:00 UT -> JD 2450383.09722222.
TEST(JulianDate, ValladoExample3_4) {
    const JulianDate jd = to_julian_date(1996, 10, 26, 14, 20, 0.0);
    EXPECT_NEAR(jd.value(), 2450383.09722222, 5e-9);
    EXPECT_DOUBLE_EQ(jd.whole, 2450382.5);
}

TEST(JulianDate, CalendarAndChronoPathsAgree) {
    const JulianDate a = to_julian_date(2024, 2, 29, 23, 59, 59.5);
    const JulianDate b = to_julian_date(utc(2024, 2, 29, 23, 59, 59, 500'000'000));
    EXPECT_DOUBLE_EQ(a.whole, b.whole);
    EXPECT_NEAR(a.fraction, b.fraction, kNanosecondInDays);
}

TEST(JulianDate, DatesBeforeUnixEpochFloorCorrectly) {
    // 1957-10-04 19:28:34 UTC (Sputnik 1 launch). The time of day must not go negative.
    const JulianDate jd = to_julian_date(utc(1957, 10, 4, 19, 28, 34));
    EXPECT_DOUBLE_EQ(jd.whole, 2436115.5);
    EXPECT_NEAR(jd.fraction, (19 * 3600 + 28 * 60 + 34) / kSecondsPerDay, 1e-15);
}

TEST(JulianDate, FractionKeepsNanosecondResolution) {
    const JulianDate a = to_julian_date(utc(2026, 11, 28, 6, 0, 0, 0));
    const JulianDate b = to_julian_date(utc(2026, 11, 28, 6, 0, 0, 1));
    // A single double JD could not resolve this (spacing ~40 µs); the split form can.
    // Tolerance: 1% of a nanosecond (~1e-16 day), about two ulps of a fraction near 0.25.
    EXPECT_NEAR(b.days_since(a), kNanosecondInDays, 0.01 * kNanosecondInDays);
    EXPECT_GT(b.fraction, a.fraction);
}

TEST(JulianDate, RoundTripToUtcIsExactToTheNanosecond) {
    for (const UtcTime t : {utc(1970, 1, 1), utc(1957, 10, 4, 19, 28, 34, 123'456'789),
                            utc(2000, 1, 1, 12), utc(2026, 11, 28, 23, 59, 59, 999'999'999),
                            utc(2100, 3, 1, 0, 0, 0, 1)}) {
        EXPECT_EQ(to_utc(to_julian_date(t)), t);
    }
}

TEST(JulianDate, ToUtcNormalisesUnconventionalSplits) {
    // Same instant (J2000.0) expressed with the whole part at noon and a negative fraction.
    const JulianDate odd{2451546.0, -1.0};
    EXPECT_EQ(to_utc(odd), utc(2000, 1, 1, 12));
}

TEST(JulianDate, RejectsInvalidCalendarInput) {
    EXPECT_THROW((void)to_julian_date(2023, 2, 29), InvalidArgumentError); // not a leap year
    EXPECT_THROW((void)to_julian_date(2024, 13, 1), InvalidArgumentError);
    EXPECT_THROW((void)to_julian_date(2024, 1, 0), InvalidArgumentError);
    EXPECT_THROW((void)to_julian_date(2024, 1, 1, 24), InvalidArgumentError);
    EXPECT_THROW((void)to_julian_date(2024, 1, 1, 0, 60), InvalidArgumentError);
    EXPECT_THROW((void)to_julian_date(2024, 1, 1, 0, 0, 60.0), InvalidArgumentError);
    EXPECT_THROW((void)to_julian_date(2024, 1, 1, 0, 0, std::nan("")), InvalidArgumentError);
}

TEST(JulianDate, ToUtcRejectsNonFiniteAndOutOfRange) {
    EXPECT_THROW((void)to_utc({std::nan(""), 0.0}), InvalidArgumentError);
    EXPECT_THROW((void)to_utc({kJdUnixEpoch + 200000.0, 0.0}), InvalidArgumentError);
}

TEST(JulianCenturies, ZeroAtJ2000AndOneCenturyLater) {
    EXPECT_DOUBLE_EQ(julian_centuries_since_j2000({2451544.5, 0.5}), 0.0);
    EXPECT_DOUBLE_EQ(julian_centuries_since_j2000({2451544.5 + 36525.0, 0.5}), 1.0);
}

// At T = 0 every term but the constant vanishes, so GMST(J2000.0) is exactly
// 67310.54841 s = 18h 41m 50.54841s = 280.46061837504°.
TEST(Gmst, EqualsDefiningConstantAtJ2000) {
    const double gmst_deg = gmst_iau82({2451544.5, 0.5}) * kRadToDeg;
    EXPECT_NEAR(gmst_deg, 280.46061837504, 1e-10);
}

// dθ/dt at T ≈ 0: (876600·3600 + 8640184.812866) s / 36525 d / 240 s·deg⁻¹ = 360.98564736629 °/day.
// One mean solar day later, GMST should therefore have advanced by 0.98564736629° (mod 360).
TEST(Gmst, AdvancesBySiderealRatePerSolarDay) {
    const double g0 = gmst_iau82({2451544.5, 0.5});
    const double g1 = gmst_iau82({2451545.5, 0.5});
    double delta_deg = (g1 - g0) * kRadToDeg;
    if (delta_deg < 0.0) {
        delta_deg += 360.0;
    }
    EXPECT_NEAR(delta_deg, 0.98564736629, 1e-9);
}

TEST(Gmst, AlwaysInZeroToTwoPi) {
    for (double d = -40000.0; d <= 40000.0; d += 123.456) {
        const double g = gmst_iau82({kJdJ2000 - 0.5 + std::floor(d), d - std::floor(d)});
        EXPECT_GE(g, 0.0);
        EXPECT_LT(g, kTwoPi);
    }
}
