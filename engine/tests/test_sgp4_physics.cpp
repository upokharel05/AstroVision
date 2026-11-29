// Independent physics checks on SGP4 output.
//
// The verification suite proves we reproduce the reference implementation. These tests check
// the output against first-order perturbation theory, which shares no code with SGP4, so a
// consistent units or frame error in both our wrapper and the reference driver would still be
// caught.
//
// Theory (Brouwer 1959; Vallado, Fundamentals of Astrodynamics and Applications, eq. 9-41):
// for the J2 zonal harmonic, the mean node and argument of perigee drift secularly at
//
//   dΩ/dt = -(3/2) n̄ J2 (R/p)² cos i
//   dω/dt = +(3/4) n̄ J2 (R/p)² (5 cos² i - 1)
//
// with p = ā(1 - e²) and n̄, ā the Brouwer (un-Kozai'd) mean motion and semi-major axis.
// SGP4's secular rates add J2² and J4 terms, about 1e-3 relative here, so the tolerances
// below are a few times that.

#include <astrovision/constants.hpp>
#include <astrovision/sgp4.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <iostream>
#include <numeric>
#include <vector>

using namespace astrovision;

namespace {

/// Drag-free near-Earth test orbit: a ≈ 8058 km, e = 0.1 (perigee ≈ 874 km altitude),
/// period 120 min (< 225 min, so the near-Earth branch of SGP4).
MeanElements test_orbit() {
    MeanElements el;
    el.catalog_number = 99001;
    el.epoch = to_julian_date(2026, 1, 1);
    el.mean_motion_rev_per_day = 12.0;
    el.eccentricity = 0.1;
    el.inclination_deg = 51.6;
    el.raan_deg = 40.0;
    el.arg_perigee_deg = 30.0;
    el.mean_anomaly_deg = 0.0;
    el.bstar = 0.0; // no drag: secular J2 effects only
    return el;
}

/// Brouwer mean motion [rad/min] from the Kozai mean motion, by the same fixed-point
/// relation SGP4 uses (Hoots & Roehrich, STR#3, eqs. for a1, δ1, a0, δ0). Re-derived here
/// so the theory side does not call SGP4.
struct BrouwerMean {
    double n_rad_min;
    double a_er;
};

BrouwerMean brouwer_mean(const MeanElements& el) {
    const double ke = 60.0 / std::sqrt(wgs72::kRadius * wgs72::kRadius * wgs72::kRadius /
                                       wgs72::kMu); // sqrt(GM) in ER^1.5/min
    const double n_kozai = el.mean_motion_rev_per_day * kTwoPi / kMinutesPerDay;
    const double cos_i = std::cos(el.inclination_deg * kDegToRad);
    const double e2 = el.eccentricity * el.eccentricity;
    const double beta3 = std::pow(1.0 - e2, 1.5);
    const double k = 0.75 * wgs72::kJ2 * (3.0 * cos_i * cos_i - 1.0) / beta3;
    const double a1 = std::pow(ke / n_kozai, 2.0 / 3.0);
    const double d1 = k / (a1 * a1);
    const double a0 = a1 * (1.0 - d1 / 3.0 - d1 * d1 - 134.0 / 81.0 * d1 * d1 * d1);
    const double d0 = k / (a0 * a0);
    const double n0 = n_kozai / (1.0 + d0);
    return {n0, std::pow(ke / n0, 2.0 / 3.0)}; // Kepler's third law with the Brouwer n̄
}

/// Osculating Ω and ω from a TEME state (two-body vectors).
struct NodeAndPerigee {
    double raan;
    double arg_perigee;
};

NodeAndPerigee osculating_angles(const TemeState& s) {
    const double mu = wgs72::kMu;
    const Vec3& r = s.position_km;
    const Vec3& v = s.velocity_km_s;
    const Vec3 h = cross(r, v);
    const Vec3 node = cross(Vec3{0, 0, 1}, h); // points to the ascending node
    const Vec3 e_vec = ((dot(v, v) - mu / norm(r)) * r - dot(r, v) * v) / mu;
    const double raan = std::atan2(h.x, -h.y);
    const Vec3 h_hat = h / norm(h);
    const double arg_perigee = std::atan2(dot(cross(node, e_vec), h_hat), dot(node, e_vec));
    return {raan, arg_perigee};
}

/// Least-squares slope of y(t) after removing 2π jumps.
double unwrapped_slope(const std::vector<double>& t, std::vector<double> y) {
    for (std::size_t k = 1; k < y.size(); ++k) {
        while (y[k] - y[k - 1] > kPi) {
            y[k] -= kTwoPi;
        }
        while (y[k] - y[k - 1] < -kPi) {
            y[k] += kTwoPi;
        }
    }
    const double n = static_cast<double>(t.size());
    const double tm = std::accumulate(t.begin(), t.end(), 0.0) / n;
    const double ym = std::accumulate(y.begin(), y.end(), 0.0) / n;
    double num = 0.0;
    double den = 0.0;
    for (std::size_t k = 0; k < t.size(); ++k) {
        num += (t[k] - tm) * (y[k] - ym);
        den += (t[k] - tm) * (t[k] - tm);
    }
    return num / den;
}

struct Rates {
    double raan_rad_day;
    double arg_perigee_rad_day;
};

Rates j2_theory(const MeanElements& el) {
    const BrouwerMean m = brouwer_mean(el);
    const double p = m.a_er * (1.0 - el.eccentricity * el.eccentricity); // [ER]
    const double ci = std::cos(el.inclination_deg * kDegToRad);
    const double n_day = m.n_rad_min * kMinutesPerDay;
    const double k = n_day * wgs72::kJ2 / (p * p);
    return {-1.5 * k * ci, 0.75 * k * (5.0 * ci * ci - 1.0)};
}

Rates fitted_from_sgp4(const MeanElements& el, double span_days, double step_min) {
    const Sgp4Propagator prop(el);
    std::vector<double> times;
    for (double t = 0.0; t <= span_days * kMinutesPerDay; t += step_min) {
        times.push_back(t);
    }
    const auto samples = prop.propagate(times);
    std::vector<double> t_day;
    std::vector<double> raan;
    std::vector<double> argp;
    for (std::size_t k = 0; k < samples.size(); ++k) {
        EXPECT_TRUE(samples[k].ok());
        const NodeAndPerigee a = osculating_angles(samples[k].state);
        t_day.push_back(times[k] / kMinutesPerDay);
        raan.push_back(a.raan);
        argp.push_back(a.arg_perigee);
    }
    return {unwrapped_slope(t_day, raan), unwrapped_slope(t_day, argp)};
}

} // namespace

TEST(Sgp4Physics, NodalRegressionMatchesFirstOrderJ2Theory) {
    const MeanElements el = test_orbit();
    const Rates theory = j2_theory(el);
    const Rates fitted = fitted_from_sgp4(el, 10.0, 5.0);
    // Hand check: n = 75.40 rad/day, ā = 1.2634 ER, p = 1.2508 ER, J2/p² = 6.920e-4,
    // cos 51.6° = 0.6211 → dΩ/dt = -1.5 · 75.40 · 6.920e-4 · 0.6211 = -0.04861 rad/day.
    EXPECT_NEAR(theory.raan_rad_day * kRadToDeg, -2.785, 0.005);
    std::cout << "[sgp4-physics] dOmega/dt fitted " << fitted.raan_rad_day * kRadToDeg
              << " deg/day, J2 theory " << theory.raan_rad_day * kRadToDeg
              << " deg/day, ratio-1 = " << fitted.raan_rad_day / theory.raan_rad_day - 1.0
              << '\n';
    EXPECT_NEAR(fitted.raan_rad_day / theory.raan_rad_day, 1.0, 2e-3)
        << "fitted " << fitted.raan_rad_day * kRadToDeg << " deg/day, theory "
        << theory.raan_rad_day * kRadToDeg << " deg/day";
}

TEST(Sgp4Physics, ApsidalRotationMatchesFirstOrderJ2Theory) {
    const MeanElements el = test_orbit();
    const Rates theory = j2_theory(el);
    // Fit over one full apsidal cycle so the J3 long-period term (∝ cos ω) averages out.
    const double cycle_days = kTwoPi / std::fabs(theory.arg_perigee_rad_day);
    const Rates fitted = fitted_from_sgp4(el, cycle_days, 30.0);
    std::cout << "[sgp4-physics] domega/dt fitted " << fitted.arg_perigee_rad_day * kRadToDeg
              << " deg/day, J2 theory " << theory.arg_perigee_rad_day * kRadToDeg
              << " deg/day, ratio-1 = "
              << fitted.arg_perigee_rad_day / theory.arg_perigee_rad_day - 1.0 << '\n';
    EXPECT_NEAR(fitted.arg_perigee_rad_day / theory.arg_perigee_rad_day, 1.0, 5e-3)
        << "fitted " << fitted.arg_perigee_rad_day * kRadToDeg << " deg/day, theory "
        << theory.arg_perigee_rad_day * kRadToDeg << " deg/day";
}

// At the critical inclination 63.4349° (5 cos² i = 1) first-order apsidal rotation vanishes;
// this is why Molniya orbits use it. SGP4's residual rate there comes only from the
// higher-order terms, so it must be tiny compared with the rate at 51.6°.
TEST(Sgp4Physics, ApsidalRotationNearlyVanishesAtCriticalInclination) {
    MeanElements el = test_orbit();
    el.inclination_deg = std::acos(std::sqrt(0.2)) * kRadToDeg; // 63.4349°
    const Rates reference = j2_theory(test_orbit());
    const Rates fitted = fitted_from_sgp4(el, 20.0, 10.0);
    EXPECT_LT(std::fabs(fitted.arg_perigee_rad_day), 0.02 * std::fabs(reference.arg_perigee_rad_day));
}

// A polar orbit (i = 90°) has cos i = 0: no first-order nodal regression.
TEST(Sgp4Physics, NoNodalRegressionForPolarOrbit) {
    MeanElements el = test_orbit();
    el.inclination_deg = 90.0;
    const Rates fitted = fitted_from_sgp4(el, 10.0, 5.0);
    EXPECT_LT(std::fabs(fitted.raan_rad_day * kRadToDeg), 1e-3); // deg/day
}

// The engine's mean-orbit summary must equal the independent Kozai → Brouwer derivation above.
TEST(Sgp4Physics, MeanOrbitMatchesIndependentBrouwerDerivation) {
    const MeanElements el = test_orbit();
    const MeanOrbit mo = Sgp4Propagator(el).mean_orbit();
    const BrouwerMean ref = brouwer_mean(el);
    EXPECT_NEAR(mo.mean_motion_brouwer_rad_min / ref.n_rad_min, 1.0, 1e-14);
    EXPECT_NEAR(mo.semi_major_axis_km / (ref.a_er * wgs72::kRadius), 1.0, 1e-14);
    EXPECT_NEAR(mo.period_min, kTwoPi / ref.n_rad_min, 1e-10);
    EXPECT_NEAR(mo.perigee_altitude_km,
                ref.a_er * wgs72::kRadius * (1.0 - el.eccentricity) - wgs72::kRadius, 1e-9);
    EXPECT_NEAR(mo.apogee_altitude_km,
                ref.a_er * wgs72::kRadius * (1.0 + el.eccentricity) - wgs72::kRadius, 1e-9);
    EXPECT_FALSE(mo.deep_space);
    // The Brouwer period is within ~J2·(R/a)² ≈ 1e-3 of the Kozai period 1440/n.
    EXPECT_NEAR(mo.period_min / (kMinutesPerDay / el.mean_motion_rev_per_day), 1.0, 2e-3);
}

// SDP4 is selected for periods ≥ 225 min (Hoots & Roehrich): GEO (1.0027 rev/day) is deep
// space with ā ≈ 42 164 km; 6.5 rev/day (221.5 min) is not; 6.3 rev/day (228.6 min) is.
TEST(Sgp4Physics, DeepSpaceBranchStartsAt225Minutes) {
    MeanElements geo = test_orbit();
    geo.mean_motion_rev_per_day = 1.00273791;
    geo.eccentricity = 0.0002;
    geo.inclination_deg = 0.05;
    const MeanOrbit g = Sgp4Propagator(geo).mean_orbit();
    EXPECT_TRUE(g.deep_space);
    EXPECT_NEAR(g.semi_major_axis_km, 42164.0, 5.0);

    MeanElements below = test_orbit();
    below.mean_motion_rev_per_day = 6.5;
    EXPECT_FALSE(Sgp4Propagator(below).mean_orbit().deep_space);
    MeanElements above = test_orbit();
    above.mean_motion_rev_per_day = 6.3;
    EXPECT_TRUE(Sgp4Propagator(above).mean_orbit().deep_space);
}

// Drag check: with positive B*, the orbit loses energy, so the osculating semi-major axis
// averaged over an orbit must shrink, and the mean motion must increase.
TEST(Sgp4Physics, PositiveDragShrinksTheOrbit) {
    MeanElements el = test_orbit();
    el.mean_motion_rev_per_day = 15.5; // ~350 km altitude, where drag matters
    el.eccentricity = 0.001;
    el.bstar = 1e-4;
    const Sgp4Propagator prop(el);
    const auto mean_sma_over_orbit = [&](double start_min) {
        double sum = 0.0;
        int n = 0;
        for (double t = start_min; t < start_min + 93.0; t += 1.0) {
            const TemeState s = prop.propagate(t).state;
            const double r = norm(s.position_km);
            const double v2 = dot(s.velocity_km_s, s.velocity_km_s);
            sum += 1.0 / (2.0 / r - v2 / wgs72::kMu); // vis-viva
            ++n;
        }
        return sum / n;
    };
    const double a_start = mean_sma_over_orbit(0.0);
    const double a_later = mean_sma_over_orbit(5.0 * kMinutesPerDay);
    EXPECT_LT(a_later, a_start);
    EXPECT_GT(a_start - a_later, 0.1); // km over 5 days: clearly above periodic noise
}
