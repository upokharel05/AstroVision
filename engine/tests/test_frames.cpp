// TEME <-> ITRF transformation tests.
//
// Published references:
//   * AIAA 2006-6753 Rev 3, Appendix C (p. 32): an ITRF state converted to TEME, with the
//     kinematic equation-of-equinoxes terms in TEME→PEF.
//   * AIAA 2006-6753 Rev 2, Appendix C, as transcribed in Skyfield's test suite
//     (skyfield/tests/test_earth_satellites.py): a TEME state converted to ITRF using GMST82
//     alone. Rev 3 revised the TEME vector by 0.00186″ of rotation; see frames.hpp.

#include <astrovision/constants.hpp>
#include <astrovision/error.hpp>
#include <astrovision/frames.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>

using namespace astrovision;
using namespace std::chrono;

namespace {

constexpr double kArcsec = kDegToRad / 3600.0;

// Precision of the published Appendix C vectors: positions carry 7 decimals (every printed
// position ends in a padding zero: "-1033.479 383 00"), velocities 9 decimals. Converting a
// rounded input to a rounded output, each output component mixes two input components with
// weights cos θ, sin θ, so the worst case is (|cos θ| + |sin θ|)·u/2 + u/2 <= (√2 + 1)·u/2,
// with u the printed unit.
constexpr double kSqrt2Plus1 = 2.414213562373095;
constexpr double kPublishedTolKm = kSqrt2Plus1 * 0.5e-7;   // 1.21e-7 km
constexpr double kPublishedTolKmS = kSqrt2Plus1 * 0.5e-9;  // 1.21e-9 km/s

/// 2004-04-06 07:51:28.386 UTC, the Appendix C epoch.
UtcTime appendix_c_epoch() {
    return sys_days{year{2004} / April / 6} + hours{7} + minutes{51} + seconds{28} +
           milliseconds{386};
}

EarthOrientation appendix_c_eop() {
    EarthOrientation eop;
    eop.ut1_minus_utc_s = -0.439961;
    eop.polar_motion_x_rad = -0.140682 * kArcsec;
    eop.polar_motion_y_rad = 0.333309 * kArcsec;
    eop.length_of_day_s = 0.0015563;
    return eop;
}

/// The paper's results were computed with the UT1 instant carried as a *single* double JD
/// (Vallado's teme2ecef takes `jdut1`), whose spacing near JD 2.45e6 is 40 µs. Evaluating
/// jd_utc = 2453101.5 + 28288.386/86400 and then jd_ut1 = jd_utc + DUT1/86400 in double
/// rounds the instant by +22.8 µs (≈ 1.3 cm of Earth rotation at this radius).
///
/// To reproduce the printed digits we feed the same quantised instant; this returns its
/// offset from the exact instant.
nanoseconds reference_time_quantisation() {
    const double whole = 2453101.5; // 2004-04-06 0h UTC
    const double utc_fraction = (7 * 3600 + 51 * 60 + 28.386) / kSecondsPerDay;
    const double dut1_days = -0.439961 / kSecondsPerDay;
    const double jd_ut1_single = (whole + utc_fraction) + dut1_days; // reference arithmetic
    const double exact_ut1_fraction = utc_fraction + dut1_days;      // ours: split, exact
    const double offset_days = (jd_ut1_single - whole) - exact_ut1_fraction;
    return nanoseconds{std::llround(offset_days * kSecondsPerDay * 1e9)};
}

double max_abs(const Vec3& a, const Vec3& b) {
    return std::max({std::fabs(a.x - b.x), std::fabs(a.y - b.y), std::fabs(a.z - b.z)});
}

void report(const char* name, double dr, double dv) {
    std::cout << std::scientific << std::setprecision(2) << "[frames] " << name
              << " max|dr_i|=" << dr << " km  max|dv_i|=" << dv << " km/s\n";
}

} // namespace

TEST(Frames, Rev3AppendixC_ItrfToTemeWithKinematicTerms) {
    const EcefState itrf{{-1033.47938300, 7901.29527540, 6380.35659580},
                         {-3.225636520, -2.872451450, 5.531924446}};
    FrameOptions options{appendix_c_eop(), TemeEquinox::gmst82_kinematic};
    const TemeState teme =
        ecef_to_teme(itrf, appendix_c_epoch() + reference_time_quantisation(), options);

    const Vec3 r_expected{5094.18010720, 6127.64470520, 6380.34453270};
    const Vec3 v_expected{-4.746131494, 0.785817998, 5.531931288};
    const double dr = max_abs(teme.position_km, r_expected);
    const double dv = max_abs(teme.velocity_km_s, v_expected);
    report("Rev3 ITRF->TEME (kinematic)", dr, dv);
    EXPECT_LE(dr, kPublishedTolKm);
    EXPECT_LE(dv, kPublishedTolKmS);
}

TEST(Frames, Rev2AppendixC_TemeToItrfWithGmstOnly) {
    const TemeState teme{{5094.18016210, 6127.64465950, 6380.34453270},
                         {-4.746131487, 0.785818041, 5.531931288}};
    FrameOptions options{appendix_c_eop(), TemeEquinox::gmst82};
    const EcefState itrf =
        teme_to_ecef(teme, appendix_c_epoch() + reference_time_quantisation(), options);

    const Vec3 r_expected{-1033.47938300, 7901.29527540, 6380.35659580};
    const Vec3 v_expected{-3.225636520, -2.872451450, 5.531924446};
    const double dr = max_abs(itrf.position_km, r_expected);
    const double dv = max_abs(itrf.velocity_km_s, v_expected);
    report("Rev2 TEME->ITRF (GMST only)", dr, dv);
    EXPECT_LE(dr, kPublishedTolKm);
    EXPECT_LE(dv, kPublishedTolKmS);
}

TEST(Frames, ReferenceTimeQuantisationIs22point8Microseconds) {
    EXPECT_NEAR(static_cast<double>(reference_time_quantisation().count()) / 1e3, 22.8, 0.1);
}

// At the exact instant our result differs from the printed one only by the Earth rotation
// over the reference's 22.8 µs quantisation: a z rotation of ω·Δt ≈ 1.66e-9 rad.
TEST(Frames, DiscrepancyAtExactInstantIsTheQuantisationRotation) {
    const TemeState teme{{5094.18016210, 6127.64465950, 6380.34453270},
                         {-4.746131487, 0.785818041, 5.531931288}};
    const FrameOptions options{appendix_c_eop(), TemeEquinox::gmst82};
    const Vec3 exact = teme_to_ecef(teme, appendix_c_epoch(), options).position_km;
    const Vec3 published{-1033.47938300, 7901.29527540, 6380.35659580};
    const double dt_s = static_cast<double>(reference_time_quantisation().count()) * 1e-9;
    // A later instant means a larger θ, so the published ITRF vector is rotated by −ω·Δt.
    const Vec3 predicted = rot3(7.2921158553e-5 * dt_s) * exact;
    const double dr_exact = max_abs(exact, published);
    const double dr_predicted = max_abs(predicted, published);
    report("Rev2 at exact instant", dr_exact, 0.0);
    report("Rev2 exact + predicted quantisation rotation", dr_predicted, 0.0);
    EXPECT_GT(dr_exact, 1e-5);           // the quantisation is clearly visible...
    EXPECT_LE(dr_predicted, kPublishedTolKm); // ...and fully accounts for the difference
}

// The Rev 2 → Rev 3 change in the example is a pure z rotation equal to the kinematic terms.
TEST(Frames, RevisionDifferenceIsTheKinematicEquinoxTerm) {
    const JulianDate jd_ut1 = ut1_julian_date(appendix_c_epoch(), -0.439961);
    const double eq_kin_arcsec = equation_of_equinoxes_kinematic(jd_ut1) / kArcsec;
    // Ω☾ ≈ 42.6° on this date: 0.00264″·sin 42.6° + 0.000063″·sin 85.2° ≈ 0.00185″.
    EXPECT_NEAR(eq_kin_arcsec, 0.00185, 0.00002);

    const Vec3 rev2{5094.18016210, 6127.64465950, 6380.34453270};
    const Vec3 rev3{5094.18010720, 6127.64470520, 6380.34453270};
    // Rotation angle about z uses the xy components only.
    const double rotation =
        std::atan2(rev2.x * rev3.y - rev2.y * rev3.x, rev2.x * rev3.x + rev2.y * rev3.y);
    // With the extra +Eq_kin in θ, the same ITRF vector maps to a TEME vector rotated by
    // +Eq_kin (counter-clockwise about z) relative to the GMST-only result.
    // 8 printed decimals at |r_xy| = 7968 km resolve ~1e-12 rad ≈ 3e-7″.
    EXPECT_NEAR(rotation / kArcsec, eq_kin_arcsec, 1e-5);
}

TEST(Frames, KinematicTermIsBoundedAndStartsIn1997) {
    EXPECT_EQ(equation_of_equinoxes_kinematic(to_julian_date(1996, 12, 31)), 0.0);
    for (int y = 1997; y <= 2100; y += 3) {
        const double eq = std::fabs(equation_of_equinoxes_kinematic(to_julian_date(y, 6, 1)));
        EXPECT_LE(eq, (0.00264 + 0.000063) * kArcsec) << y;
    }
}

TEST(Frames, RoundTripIsIdentity) {
    const TemeState teme{{-2104.1, 6420.9, 1932.0}, {-6.41, -1.73, 3.98}};
    const UtcTime t = sys_days{year{2026} / November / 28} + hours{21} + minutes{3};
    for (const TemeEquinox eq : {TemeEquinox::gmst82, TemeEquinox::gmst82_kinematic}) {
        const FrameOptions options{appendix_c_eop(), eq};
        const TemeState back = ecef_to_teme(teme_to_ecef(teme, t, options), t, options);
        EXPECT_LT(max_abs(back.position_km, teme.position_km), 1e-11);
        EXPECT_LT(max_abs(back.velocity_km_s, teme.velocity_km_s), 1e-14);
    }
}

// A point fixed on the rotating Earth must appear in TEME to move eastward at ω⊕ × r.
TEST(Frames, EarthFixedPointMovesAtEarthRotationRateInTeme) {
    const EcefState ground{{wgs84::kSemiMajorAxis, 0.0, 0.0}, {0.0, 0.0, 0.0}}; // 0°N 0°E
    const UtcTime t = sys_days{year{2026} / January / 1};
    const TemeState teme = ecef_to_teme(ground, t, {});
    const Vec3 expected_v = cross(Vec3{0, 0, kEarthRotationRate}, teme.position_km);
    EXPECT_LT(max_abs(teme.velocity_km_s, expected_v), 1e-15);
    // |v| = ω⊕ · a = 0.4651 km/s at the equator.
    EXPECT_NEAR(norm(teme.velocity_km_s), 0.46510, 1e-5);
}

// Conversely, an inertially fixed point drifts westward in ITRF.
TEST(Frames, InertiallyFixedPointDriftsWestwardInItrf) {
    const TemeState fixed{{7000.0, 0.0, 0.0}, {0.0, 0.0, 0.0}};
    const EcefState ecef = teme_to_ecef(fixed, sys_days{year{2026} / January / 1}, {});
    // Westward: the angular momentum of the apparent motion points along -z.
    EXPECT_LT(cross(ecef.position_km, ecef.velocity_km_s).z, 0.0);
    EXPECT_NEAR(norm(ecef.velocity_km_s), kEarthRotationRate * 7000.0, 1e-12);
}

// The GMST angle at J2000.0 plus Earth rotation: a UT1 offset of Δt rotates the ITRF position
// by ω⊕·Δt about z (here 0.5 s → 3.65e-5 rad).
TEST(Frames, Ut1OffsetRotatesAboutZByEarthRotation) {
    const TemeState teme{{7000.0, 0.0, 0.0}, {0.0, 7.5, 0.0}};
    const UtcTime t = sys_days{year{2026} / January / 1};
    FrameOptions a;
    FrameOptions b;
    b.eop.ut1_minus_utc_s = 0.5;
    const Vec3 ra = teme_to_ecef(teme, t, a).position_km;
    const Vec3 rb = teme_to_ecef(teme, t, b).position_km;
    const double angle = std::atan2(ra.x * rb.y - ra.y * rb.x, ra.x * rb.x + ra.y * rb.y);
    // θ increases with UT1 at the sidereal rate (dθ_GMST/dt), so the ITRF longitude decreases.
    // Each GMST evaluation is exact to ~3e-13 rad (see test_bindings.py), so 2e-12 rad.
    EXPECT_NEAR(angle, -0.5 * 7.2921158553e-5, 2e-12);
}

TEST(Frames, PolarMotionMatrixIsOrthonormal) {
    const Mat3 w = polar_motion_matrix(0.3 * kArcsec, -0.4 * kArcsec);
    const Mat3 i = w * w.transposed();
    for (std::size_t k = 0; k < 3; ++k) {
        EXPECT_LT(max_abs(i.rows[k], Mat3::identity().rows[k]), 1e-15);
    }
    // 0.5″ of polar motion moves a surface point by ~a·0.5″ ≈ 15.5 m.
    const Vec3 pole{0.0, 0.0, wgs84::kSemiMinorAxis};
    const Vec3 moved = polar_motion_matrix(0.5 * kArcsec, 0.0).transposed() * pole;
    EXPECT_NEAR(norm(moved - pole) * 1000.0, 15.5, 0.1);
}

TEST(Frames, RejectsImplausibleEarthOrientation) {
    const TemeState s{{7000.0, 0.0, 0.0}, {0.0, 7.5, 0.0}};
    const UtcTime t = sys_days{year{2026} / January / 1};
    FrameOptions bad_units;
    bad_units.eop.polar_motion_x_rad = 0.2; // arcseconds passed as radians
    EXPECT_THROW((void)teme_to_ecef(s, t, bad_units), InvalidArgumentError);
    FrameOptions bad_dut1;
    bad_dut1.eop.ut1_minus_utc_s = 37.0; // TAI-UTC confused with DUT1
    EXPECT_THROW((void)teme_to_ecef(s, t, bad_dut1), InvalidArgumentError);
    FrameOptions nan_lod;
    nan_lod.eop.length_of_day_s = std::nan("");
    EXPECT_THROW((void)ecef_to_teme({s.position_km, s.velocity_km_s}, t, nan_lod),
                 InvalidArgumentError);
}
