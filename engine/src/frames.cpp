// TEME <-> ITRF transformations, following Vallado, Crawford, Hujsak & Kelso,
// "Revisiting Spacetrack Report #3", AIAA 2006-6753, Appendix C and teme2ecef/ecef2teme.
// https://celestrak.org/publications/AIAA/2006-6753/

#include <astrovision/constants.hpp>
#include <astrovision/error.hpp>
#include <astrovision/frames.hpp>

#include <cmath>

namespace astrovision {

namespace {

constexpr double kArcsecToRad = kDegToRad / 3600.0;

/// After this date (1997 Jan 1, JD 2450449.5) the kinematic terms are part of the equation
/// of the equinoxes, as in Vallado's teme2ecef.
constexpr double kKinematicTermsStartJd = 2450449.5;

void require_finite_eop(const EarthOrientation& eop) {
    if (!std::isfinite(eop.ut1_minus_utc_s) || !std::isfinite(eop.polar_motion_x_rad) ||
        !std::isfinite(eop.polar_motion_y_rad) || !std::isfinite(eop.length_of_day_s)) {
        throw InvalidArgumentError("Earth orientation parameters must be finite");
    }
    // Physical sanity bounds: DUT1 is kept within ±0.9 s by leap seconds, polar motion is
    // below 1″, and LOD is a few milliseconds. Looser limits catch unit mistakes (e.g.
    // arcseconds or milliseconds passed where radians or seconds are expected).
    if (std::fabs(eop.ut1_minus_utc_s) > 1.0) {
        throw InvalidArgumentError("|UT1 - UTC| must be <= 1 s");
    }
    if (std::fabs(eop.polar_motion_x_rad) > 5.0 * kArcsecToRad ||
        std::fabs(eop.polar_motion_y_rad) > 5.0 * kArcsecToRad) {
        throw InvalidArgumentError("polar motion must be given in radians (|x_p|, |y_p| <= 5\")");
    }
    if (std::fabs(eop.length_of_day_s) > 0.01) {
        throw InvalidArgumentError("LOD must be given in seconds (|LOD| <= 0.01 s)");
    }
}

} // namespace

TemeEcefTransform::TemeEcefTransform(UtcTime t_utc, const FrameOptions& options) {
    require_finite_eop(options.eop);
    const JulianDate jd_ut1 = ut1_julian_date(t_utc, options.eop.ut1_minus_utc_s);
    teme_to_pef_ = rot3(teme_to_pef_angle(jd_ut1, options.equinox));
    pef_to_itrf_ =
        polar_motion_matrix(options.eop.polar_motion_x_rad, options.eop.polar_motion_y_rad)
            .transposed();
    omega_ = Vec3{0.0, 0.0, earth_rotation_rate(options.eop.length_of_day_s)};
}

EcefState TemeEcefTransform::to_ecef(const TemeState& teme) const {
    const Vec3 r_pef = teme_to_pef_ * teme.position_km;
    // Transport theorem: velocity seen in the rotating frame loses ω × r.
    const Vec3 v_pef = teme_to_pef_ * teme.velocity_km_s - cross(omega_, r_pef);
    return EcefState{pef_to_itrf_ * r_pef, pef_to_itrf_ * v_pef};
}

TemeState TemeEcefTransform::to_teme(const EcefState& ecef) const {
    const Mat3 itrf_to_pef = pef_to_itrf_.transposed();
    const Mat3 pef_to_teme = teme_to_pef_.transposed();
    const Vec3 r_pef = itrf_to_pef * ecef.position_km;
    const Vec3 v_pef = itrf_to_pef * ecef.velocity_km_s;
    return TemeState{pef_to_teme * r_pef, pef_to_teme * (v_pef + cross(omega_, r_pef))};
}

JulianDate ut1_julian_date(UtcTime t_utc, double ut1_minus_utc_s) {
    if (!std::isfinite(ut1_minus_utc_s)) {
        throw InvalidArgumentError("UT1 - UTC must be finite");
    }
    const JulianDate utc = to_julian_date(t_utc);
    // The fraction may leave [0, 1) by a few µs; every consumer handles unnormalised splits.
    return JulianDate{utc.whole, utc.fraction + ut1_minus_utc_s / kSecondsPerDay};
}

double equation_of_equinoxes_kinematic(const JulianDate& jd_ut1) {
    if (jd_ut1.value() <= kKinematicTermsStartJd) {
        return 0.0;
    }
    const double t = julian_centuries_since_j2000(jd_ut1);
    // Mean longitude of the Moon's ascending node, IAU 1980 (Vallado eq. 3-82) [deg].
    const double moon_node_deg =
        125.04452222 + (-6962890.5390 * t + 7.455 * t * t + 0.008 * t * t * t) / 3600.0;
    const double node = std::fmod(moon_node_deg, 360.0) * kDegToRad;
    return (0.00264 * std::sin(node) + 0.000063 * std::sin(2.0 * node)) * kArcsecToRad;
}

double teme_to_pef_angle(const JulianDate& jd_ut1, TemeEquinox equinox) {
    double theta = gmst_iau82(jd_ut1);
    if (equinox == TemeEquinox::gmst82_kinematic) {
        theta += equation_of_equinoxes_kinematic(jd_ut1);
    }
    theta = std::fmod(theta, kTwoPi);
    return theta < 0.0 ? theta + kTwoPi : theta;
}

Mat3 polar_motion_matrix(double x_p_rad, double y_p_rad) {
    return rot1(y_p_rad) * rot2(x_p_rad);
}

double earth_rotation_rate(double length_of_day_s) {
    return kEarthRotationRate * (1.0 - length_of_day_s / kSecondsPerDay);
}

EcefState teme_to_ecef(const TemeState& teme, UtcTime t_utc, const FrameOptions& options) {
    return TemeEcefTransform(t_utc, options).to_ecef(teme);
}

TemeState ecef_to_teme(const EcefState& ecef, UtcTime t_utc, const FrameOptions& options) {
    return TemeEcefTransform(t_utc, options).to_teme(ecef);
}

} // namespace astrovision
