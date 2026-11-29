// Sun position and illumination: physical checks. The precise comparison against JPL DE421
// is in engine/tests/python/test_sun_passes_skyfield.py.

#include <astrovision/constants.hpp>
#include <astrovision/sun.hpp>

#include <gtest/gtest.h>

#include <cmath>

using namespace astrovision;

namespace {

Vec3 sun_at(int y, int mo, int d, int h = 0, int mi = 0) {
    return sun_position_mod_km(to_julian_date(y, mo, d, h, mi, 0.0));
}

double declination_deg(const Vec3& r) { return std::asin(r.z / norm(r)) * kRadToDeg; }

double right_ascension_deg(const Vec3& r) {
    const double ra = std::atan2(r.y, r.x) * kRadToDeg;
    return ra < 0 ? ra + 360.0 : ra;
}

} // namespace

// Earth's 2026 perihelion (Jan 3) and aphelion (Jul 6).
TEST(Sun, DistanceAtPerihelionAndAphelion) {
    EXPECT_NEAR(norm(sun_at(2026, 1, 3, 17)) / kAstronomicalUnitKm, 0.98329, 2e-4);
    EXPECT_NEAR(norm(sun_at(2026, 7, 6, 18)) / kAstronomicalUnitKm, 1.01671, 2e-4);
}

// Solstices 2026: June 21 08:24 UTC, December 21 20:50 UTC. The declination is stationary
// there, so even an hour of timing error changes it by < 1e-4°.
TEST(Sun, DeclinationAtSolsticesIsTheObliquity) {
    EXPECT_NEAR(declination_deg(sun_at(2026, 6, 21, 8, 24)), 23.436, 0.01);
    EXPECT_NEAR(declination_deg(sun_at(2026, 12, 21, 20, 50)), -23.436, 0.01);
}

// March equinox 2026-03-20 14:46 UTC: the Sun crosses the equator at RA 0. The declination
// changes by ~0.4°/day there, so 0.05° allows about 3 h of timing uncertainty.
TEST(Sun, EquinoxCrossesTheEquatorAtZeroRightAscension) {
    const Vec3 r = sun_at(2026, 3, 20, 14, 46);
    EXPECT_NEAR(declination_deg(r), 0.0, 0.05);
    const double ra = right_ascension_deg(r);
    EXPECT_LT(std::min(ra, 360.0 - ra), 0.05);
}

TEST(Illumination, SunwardAndAntisunwardSides) {
    const Vec3 sun{kAstronomicalUnitKm, 0.0, 0.0};
    EXPECT_TRUE(is_sunlit({7000.0, 0.0, 0.0}, sun));     // on the day side
    EXPECT_FALSE(is_sunlit({-7000.0, 0.0, 0.0}, sun));   // directly behind the Earth
    EXPECT_FALSE(is_sunlit({-42164.0, 0.0, 0.0}, sun));  // GEO in eclipse (equinox season)
    EXPECT_TRUE(is_sunlit({0.0, 7000.0, 0.0}, sun));     // dawn/dusk terminator orbit
}

// The shadow boundary is the cylinder of radius R around the anti-Sun axis (the Sun is far
// enough that the Sun-centre cone is a cylinder to 5e-5 relative).
TEST(Illumination, BoundaryAtOneEarthRadiusFromTheShadowAxis) {
    const Vec3 sun{kAstronomicalUnitKm, 0.0, 0.0};
    EXPECT_TRUE(is_sunlit({-7000.0, kShadowEarthRadiusKm + 1.0, 0.0}, sun));
    EXPECT_FALSE(is_sunlit({-7000.0, kShadowEarthRadiusKm - 1.0, 0.0}, sun));
    EXPECT_TRUE(is_sunlit({-7000.0, 0.0, kShadowEarthRadiusKm + 1.0}, sun));
}
