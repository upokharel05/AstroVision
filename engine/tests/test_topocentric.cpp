#include <astrovision/constants.hpp>
#include <astrovision/error.hpp>
#include <astrovision/topocentric.hpp>

#include <gtest/gtest.h>

#include <cmath>

using namespace astrovision;

namespace {

const Geodetic kBoulder = Geodetic::from_degrees(40.015, -105.27, 1.655);

Vec3 enu_axis(const Observer& o, int row) {
    return o.itrf_to_enu().rows[static_cast<std::size_t>(row)];
}

double wrapped_diff(double a, double b) { return std::remainder(a - b, kTwoPi); }

} // namespace

TEST(Topocentric, EnuBasisIsRightHandedAndOrthonormal) {
    const Observer o(kBoulder);
    const Vec3 e = enu_axis(o, 0);
    const Vec3 n = enu_axis(o, 1);
    const Vec3 u = enu_axis(o, 2);
    EXPECT_NEAR(dot(e, n), 0.0, 1e-15);
    EXPECT_NEAR(dot(n, u), 0.0, 1e-15);
    EXPECT_NEAR(norm(u), 1.0, 1e-15);
    const Vec3 c = cross(e, n);
    EXPECT_NEAR(norm(c - u), 0.0, 1e-15); // E × N = U
    // "Up" is the ellipsoid normal, not the geocentric radial direction. In the meridian plane
    // the angle between them is the geodetic minus geocentric latitude (≈ 0.189° at 40°N).
    const Vec3 radial = o.position_itrf_km() / norm(o.position_itrf_km());
    const double expected = kBoulder.latitude_rad - geocentric_latitude(o.position_itrf_km());
    EXPECT_NEAR(std::atan2(norm(cross(radial, u)), dot(radial, u)), expected, 1e-12);
    EXPECT_NEAR(expected * kRadToDeg, 0.1894, 1e-3);
}

TEST(Topocentric, SatelliteOnTheNormalIsAtZenithAtHeightDifference) {
    const Observer o(kBoulder);
    Geodetic above = kBoulder;
    above.height_km = 500.0;
    const LookAngles la = look_angles(o, {geodetic_to_ecef(above), {0.0, 0.0, 0.0}});
    EXPECT_NEAR(la.elevation_rad, kPi / 2.0, 1e-12);
    EXPECT_NEAR(la.range_km, 500.0 - 1.655, 1e-10);
}

TEST(Topocentric, CardinalDirections) {
    const Observer o(kBoulder);
    const struct {
        int axis;
        double sign;
        double azimuth_deg;
    } cases[] = {{1, +1.0, 0.0}, {0, +1.0, 90.0}, {1, -1.0, 180.0}, {0, -1.0, 270.0}};
    for (const auto& c : cases) {
        const Vec3 r = o.position_itrf_km() + c.sign * 100.0 * enu_axis(o, c.axis);
        const LookAngles la = look_angles(o, {r, {0.0, 0.0, 0.0}});
        EXPECT_NEAR(wrapped_diff(la.azimuth_rad, c.azimuth_deg * kDegToRad), 0.0, 1e-12)
            << c.azimuth_deg;
        EXPECT_NEAR(la.elevation_rad, 0.0, 1e-12);
        EXPECT_NEAR(la.range_km, 100.0, 1e-10);
    }
}

TEST(Topocentric, ElevationOf45DegreesNorthEast) {
    const Observer o(kBoulder);
    const Vec3 dir = (enu_axis(o, 0) + enu_axis(o, 1)) / std::sqrt(2.0) + enu_axis(o, 2);
    const LookAngles la = look_angles(o, {o.position_itrf_km() + 1000.0 * dir, {0, 0, 0}});
    EXPECT_NEAR(la.azimuth_rad * kRadToDeg, 45.0, 1e-10);
    EXPECT_NEAR(la.elevation_rad * kRadToDeg, 45.0, 1e-10);
    EXPECT_NEAR(la.range_km, 1000.0 * std::sqrt(2.0), 1e-9);
}

TEST(Topocentric, RangeRateIsRadialVelocityComponent) {
    const Observer o(kBoulder);
    const Vec3 rho_hat = enu_axis(o, 2);
    const Vec3 r = o.position_itrf_km() + 800.0 * rho_hat;
    // Receding at 2 km/s, plus 5 km/s across the line of sight (no effect on range-rate).
    const Vec3 v = 2.0 * rho_hat + 5.0 * enu_axis(o, 0);
    EXPECT_NEAR(look_angles(o, {r, v}).range_rate_km_s, 2.0, 1e-14);
    EXPECT_NEAR(look_angles(o, {r, -1.0 * v}).range_rate_km_s, -2.0, 1e-14);
}

// A satellite at altitude h is on the geometric horizon of an observer on a sphere of radius R
// at central angle γ = acos(R/(R+h)). With a spherical-Earth placement along the local
// radial at the equator (where geodetic and geocentric directions coincide) the elevation
// must be ~0.
TEST(Topocentric, GeometricHorizonAtEquator) {
    const Observer o(Geodetic::from_degrees(0.0, 0.0, 0.0));
    const double r_obs = wgs84::kSemiMajorAxis;
    const double r_sat = r_obs + 500.0;
    const double gamma = std::acos(r_obs / r_sat); // in the equatorial plane
    const Vec3 sat{r_sat * std::cos(gamma), r_sat * std::sin(gamma), 0.0};
    const LookAngles la = look_angles(o, {sat, {0, 0, 0}});
    EXPECT_NEAR(la.elevation_rad, 0.0, 1e-12);
    EXPECT_NEAR(la.azimuth_rad * kRadToDeg, 90.0, 1e-10); // due east
    EXPECT_NEAR(la.range_km, std::sqrt(r_sat * r_sat - r_obs * r_obs), 1e-9);
}

TEST(Topocentric, RejectsCoincidentPoints) {
    const Observer o(kBoulder);
    EXPECT_THROW((void)look_angles(o, {o.position_itrf_km(), {0, 0, 0}}), InvalidArgumentError);
}
