#pragma once
/// @file frames.hpp
/// Transformations between SGP4's TEME frame and the Earth-fixed ITRF (ECEF).
///
/// Reference: Vallado, Crawford, Hujsak & Kelso, "Revisiting Spacetrack Report #3",
/// AIAA 2006-6753 (2006), Appendix C, and Vallado's `teme2ecef`/`ecef2teme`.
/// https://celestrak.org/publications/AIAA/2006-6753/
///
///   r_PEF  = ROT3(θ) · r_TEME                     θ = θ_GMST82(UT1) [+ Eq_kin]
///   v_PEF  = ROT3(θ) · v_TEME − ω⊕ × r_PEF         ω⊕ = 7.29211514670698e-5 (1 − LOD/86400) ẑ
///   r_ITRF = Wᵀ · r_PEF,  v_ITRF = Wᵀ · v_PEF      W = ROT1(y_p) · ROT2(x_p)
///
/// ROTn are passive rotations (vec3.hpp). PEF is the pseudo-Earth-fixed frame: Earth-fixed
/// except for polar motion.
///
/// Error budget when Earth orientation parameters are left at zero:
///   * UT1 ≈ UTC: |DUT1| < 0.9 s → up to 0.9 s × 465 m/s ≈ 420 m east-west at the equator.
///   * No polar motion: |x_p|, |y_p| ≲ 0.5″ → ≲ 15 m.
///   * LOD = 0: ~2e-8 relative change in ω⊕ → ≲ 1e-5 m/s in LEO velocity.
/// All are far below SGP4's own ~1 km error at epoch, but supply EOP for best results.

#include <astrovision/sgp4.hpp>
#include <astrovision/time.hpp>
#include <astrovision/vec3.hpp>

#include <cstdint>

namespace astrovision {

/// IERS Earth orientation parameters for one instant.
struct EarthOrientation {
    double ut1_minus_utc_s{0.0};  ///< DUT1 = UT1 − UTC [s], |DUT1| < 0.9 s
    double polar_motion_x_rad{0.0}; ///< x_p [rad]
    double polar_motion_y_rad{0.0}; ///< y_p [rad]
    double length_of_day_s{0.0};  ///< LOD, excess length of day [s] (~0.001 s)
};

/// Definition of TEME's equinox relative to PEF.
///
/// AIAA 2006-6753 Rev 3 (Appendix C, eq. C-1) places the TEME ("uniform") equinox between
/// PEF and true-of-date by splitting the 1982 equation of the equinoxes: TEME→PEF includes
/// the *kinematic* terms 0.00264″ sin Ω☾ + 0.000063″ sin 2Ω☾ (applied after 1997, as in
/// IAU practice). Rev 2 of the paper, python-sgp4 and Skyfield use GMST alone. The two
/// differ by at most 0.0027″ (≈ 8 cm in LEO, 55 cm at GEO).
enum class TemeEquinox : std::uint8_t {
    gmst82_kinematic, ///< θ = GMST82 + kinematic equation-of-equinoxes terms (Rev 3; default)
    gmst82,           ///< θ = GMST82 (Rev 2; python-sgp4 and Skyfield convention)
};

struct FrameOptions {
    EarthOrientation eop{};
    TemeEquinox equinox{TemeEquinox::gmst82_kinematic};
};

/// Position and velocity in the ITRF (Earth-centred, Earth-fixed).
struct EcefState {
    Vec3 position_km;
    Vec3 velocity_km_s;
};

/// UT1 Julian date for a UTC instant: UTC + DUT1.
[[nodiscard]] JulianDate ut1_julian_date(UtcTime t_utc, double ut1_minus_utc_s);

/// Kinematic terms of the 1982 equation of the equinoxes [rad]:
/// 0.00264″ sin Ω☾ + 0.000063″ sin 2Ω☾, zero before 1997 (JD 2450449.5), where Ω☾ is the
/// mean longitude of the Moon's ascending node (IAU 1980 series).
/// The series is formally in TT; evaluating it with UT1 changes Ω☾ by < 2e-4″ (a 64 s
/// offset), which alters the result by < 1e-12 rad.
[[nodiscard]] double equation_of_equinoxes_kinematic(const JulianDate& jd_ut1);

/// The angle θ of ROT3(θ) taking TEME to PEF [rad, in [0, 2π)].
[[nodiscard]] double teme_to_pef_angle(const JulianDate& jd_ut1, TemeEquinox equinox);

/// Polar-motion matrix W = ROT1(y_p) · ROT2(x_p), with r_PEF = W · r_ITRF (Vallado `polarm`,
/// IAU-1980 form).
[[nodiscard]] Mat3 polar_motion_matrix(double x_p_rad, double y_p_rad);

/// Earth's rotation rate including the LOD correction [rad/s].
[[nodiscard]] double earth_rotation_rate(double length_of_day_s);

/// The TEME ↔ ITRF transform at one instant, with the instant-dependent parts (GMST,
/// polar-motion matrix, Earth rate) computed once. Use it to convert many states at the
/// same time. teme_to_ecef()/ecef_to_teme() use it internally, so both paths run the same
/// arithmetic and give bit-identical results.
class TemeEcefTransform {
public:
    /// @throws InvalidArgumentError for non-finite or implausible Earth orientation values.
    explicit TemeEcefTransform(UtcTime t_utc, const FrameOptions& options = {});

    [[nodiscard]] EcefState to_ecef(const TemeState& teme) const;
    [[nodiscard]] TemeState to_teme(const EcefState& ecef) const;

private:
    Mat3 teme_to_pef_;  // ROT3(θ)
    Mat3 pef_to_itrf_;  // Wᵀ
    Vec3 omega_;        // Earth's angular velocity in PEF [rad/s]
};

/// TEME → ITRF for a state at UTC instant `t_utc`.
[[nodiscard]] EcefState teme_to_ecef(const TemeState& teme, UtcTime t_utc,
                                     const FrameOptions& options = {});

/// ITRF → TEME: the exact inverse of teme_to_ecef().
[[nodiscard]] TemeState ecef_to_teme(const EcefState& ecef, UtcTime t_utc,
                                     const FrameOptions& options = {});

} // namespace astrovision
