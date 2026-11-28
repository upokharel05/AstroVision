#include <astrovision/constants.hpp>
#include <astrovision/error.hpp>
#include <astrovision/geodesy.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <iostream>
#include <vector>

using namespace astrovision;

namespace {

double max_abs(const Vec3& a, const Vec3& b) {
    return std::max({std::fabs(a.x - b.x), std::fabs(a.y - b.y), std::fabs(a.z - b.z)});
}

/// Heights covering the use cases: below the ellipsoid (Dead Sea/ocean trenches), the surface,
/// mountains, LEO, MEO (GPS), GEO, and well beyond.
const std::vector<double> kHeightsKm{-10.0, 0.0, 4.4, 400.0, 20200.0, 35786.0, 100000.0};

std::vector<double> latitudes_deg() {
    std::vector<double> lats;
    for (double lat = -90.0; lat <= 90.0; lat += 1.0) {
        lats.push_back(lat);
    }
    // Near the pole and the equator, where naive height formulas lose precision.
    for (const double d : {1e-9, 1e-6, 1e-3}) {
        lats.insert(lats.end(), {90.0 - d, -90.0 + d, d, -d});
    }
    return lats;
}

} // namespace

TEST(Geodesy, ReferencePoints) {
    const Vec3 equator = geodetic_to_ecef(Geodetic::from_degrees(0.0, 0.0, 0.0));
    EXPECT_NEAR(equator.x, wgs84::kSemiMajorAxis, 1e-12);
    EXPECT_NEAR(equator.y, 0.0, 1e-12);
    EXPECT_NEAR(equator.z, 0.0, 1e-12);

    const Vec3 lon90 = geodetic_to_ecef(Geodetic::from_degrees(0.0, 90.0, 1.0));
    EXPECT_NEAR(lon90.y, wgs84::kSemiMajorAxis + 1.0, 1e-12);

    const Vec3 north_pole = geodetic_to_ecef(Geodetic::from_degrees(90.0, 0.0, 0.0));
    EXPECT_NEAR(north_pole.z, wgs84::kSemiMinorAxis, 1e-9); // b = 6356.752314245 km
    EXPECT_NEAR(wgs84::kSemiMinorAxis, 6356.752314245, 1e-9);

    const Geodetic g = ecef_to_geodetic({0.0, 0.0, -wgs84::kSemiMinorAxis - 2.0});
    EXPECT_DOUBLE_EQ(g.latitude_rad, -kPi / 2.0);
    EXPECT_DOUBLE_EQ(g.longitude_rad, 0.0); // undefined on the axis; reported as 0
    EXPECT_NEAR(g.height_km, 2.0, 1e-12);
}

// Exactness proof for the inverse: the forward map is closed form, so ECEF → geodetic → ECEF
// returning the input to round-off over the whole domain shows the iteration converged to the
// exact geodetic coordinates.
TEST(Geodesy, RoundTripEcefGeodeticEcefIsExact) {
    double worst = 0.0;
    for (const double h : kHeightsKm) {
        for (const double lat : latitudes_deg()) {
            for (double lon = -180.0; lon <= 180.0; lon += 7.5) {
                const Vec3 r = geodetic_to_ecef(Geodetic::from_degrees(lat, lon, h));
                const Vec3 back = geodetic_to_ecef(ecef_to_geodetic(r));
                const double rel = max_abs(back, r) / norm(r);
                worst = std::max(worst, rel);
                // A few ulps (ε = 2.2e-16) from trigonometry and products; a non-converged
                // iteration would show ~1e-9 or worse.
                ASSERT_LE(rel, 1e-15) << "lat=" << lat << " lon=" << lon << " h=" << h;
            }
        }
    }
    std::cout << "[geodesy] round trip worst |dr|/|r| = " << worst << '\n';
}

TEST(Geodesy, RoundTripGeodeticEcefGeodeticIsExact) {
    for (const double h : kHeightsKm) {
        for (const double lat : latitudes_deg()) {
            const Geodetic g = Geodetic::from_degrees(lat, 33.3, h);
            const Geodetic back = ecef_to_geodetic(geodetic_to_ecef(g));
            // A latitude error δφ moves the point by (N + h)·δφ; compare that in km.
            const double scale = wgs84::kSemiMajorAxis + std::fabs(h);
            EXPECT_LE(std::fabs(back.latitude_rad - g.latitude_rad) * scale, 1e-10)
                << "lat=" << lat << " h=" << h;
            EXPECT_NEAR(back.height_km, h, 1e-10 + 1e-15 * scale) << "lat=" << lat << " h=" << h;
            if (std::fabs(lat) < 90.0) {
                EXPECT_NEAR(back.longitude_rad, g.longitude_rad, 1e-15);
            }
        }
    }
}

// Geodetic and geocentric latitude differ most near 45°, by ~0.1924° (11.5′) at the surface:
// tan φ_gc = (1 − e²) tan φ_gd, so the difference at 45° is 45° − atan(1 − e²).
TEST(Geodesy, GeodeticMinusGeocentricLatitudePeaksNear45Degrees) {
    double peak = 0.0;
    double peak_lat = 0.0;
    for (double lat = 0.0; lat <= 90.0; lat += 0.25) {
        const Vec3 r = geodetic_to_ecef(Geodetic::from_degrees(lat, 0.0, 0.0));
        const double diff = (lat * kDegToRad - geocentric_latitude(r)) * kRadToDeg;
        if (diff > peak) {
            peak = diff;
            peak_lat = lat;
        }
    }
    EXPECT_NEAR(peak, 0.19242, 1e-4);
    EXPECT_NEAR(peak_lat, 45.0, 0.25);
}

TEST(Geodesy, HeightIsDistanceAlongTheNormal) {
    // Moving 1 km along the outward normal from a surface point raises h by exactly 1 km.
    const Geodetic g = Geodetic::from_degrees(-33.9, 18.4, 0.0); // Cape Town
    const Vec3 surface = geodetic_to_ecef(g);
    const Vec3 up{std::cos(g.latitude_rad) * std::cos(g.longitude_rad),
                  std::cos(g.latitude_rad) * std::sin(g.longitude_rad), std::sin(g.latitude_rad)};
    const Geodetic lifted = ecef_to_geodetic(surface + up);
    EXPECT_NEAR(lifted.height_km, 1.0, 1e-12);
    EXPECT_NEAR(lifted.latitude_rad, g.latitude_rad, 1e-15);
}

TEST(Geodesy, LongitudeNormalisedAndInputValidated) {
    EXPECT_NEAR(Geodetic::from_degrees(0.0, 190.0, 0.0).longitude_rad * kRadToDeg, -170.0, 1e-12);
    EXPECT_NEAR(Geodetic::from_degrees(0.0, -180.0, 0.0).longitude_rad * kRadToDeg, 180.0, 1e-12);
    EXPECT_THROW((void)Geodetic::from_degrees(90.5, 0.0, 0.0), InvalidArgumentError);
    EXPECT_THROW((void)Geodetic::from_degrees(std::nan(""), 0.0, 0.0), InvalidArgumentError);
    EXPECT_THROW((void)ecef_to_geodetic({0.1, 0.2, 0.3}), InvalidArgumentError); // near centre
    EXPECT_THROW((void)ecef_to_geodetic({std::nan(""), 0.0, 7000.0}), InvalidArgumentError);
}
