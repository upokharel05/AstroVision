// Pass prediction: structural and geometric checks. Timing is cross-checked against Skyfield
// in engine/tests/python/test_sun_passes_skyfield.py.

#include <astrovision/constants.hpp>
#include <astrovision/error.hpp>
#include <astrovision/passes.hpp>
#include <astrovision/tle.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>

using namespace astrovision;
using namespace std::chrono;

namespace {

// ISS from the CelesTrak fixture (epoch 2026-11-28 00:58 UTC).
Sgp4Propagator iss() {
    return Sgp4Propagator(
        parse_tle("1 25544U 98067A   26332.04031741  .00004674  00000+0  90938-4 0  9999",
                  "2 25544  51.6312 209.2135 0007395  72.8625 287.3173 15.49639368597158"));
}

const Observer kBoulder(Geodetic::from_degrees(40.015, -105.27, 1.655));
const UtcTime kStart = sys_days{year{2026} / November / 28} + hours{1};

double deg(double rad) { return rad * kRadToDeg; }

} // namespace

TEST(Passes, IssPassesAreConsistent) {
    PassOptions opt;
    opt.min_elevation_rad = 10.0 * kDegToRad;
    const PassSearch r = find_passes(iss(), kBoulder, kStart, kStart + hours{48}, opt);
    EXPECT_EQ(r.status, Sgp4Status::ok);
    EXPECT_NEAR(r.step_s, 55.8, 0.1); // period 92.9 min / 100
    ASSERT_GE(r.passes.size(), 3u);

    const Sgp4Propagator prop = iss();
    UtcTime previous_set = kStart;
    for (const Pass& p : r.passes) {
        EXPECT_LT(p.rise.time, p.culmination.time);
        EXPECT_LT(p.culmination.time, p.set.time);
        EXPECT_GE(p.rise.time, previous_set);
        previous_set = p.set.time;
        // Rise and set are where the elevation crosses the threshold (bisected to 1 ms;
        // the ISS rises at ≤ ~1°/s near the horizon).
        EXPECT_NEAR(deg(p.rise.elevation_rad), 10.0, 1e-3);
        EXPECT_NEAR(deg(p.set.elevation_rad), 10.0, 1e-3);
        // The culmination is a maximum: ±5 s around it the satellite is lower.
        for (const auto offset : {seconds{-5}, seconds{5}}) {
            const PassSearch probe = find_passes(prop, kBoulder, p.culmination.time + offset - seconds{1},
                                                 p.culmination.time + offset + seconds{1}, opt);
            ASSERT_FALSE(probe.passes.empty());
            EXPECT_LT(probe.passes.front().culmination.elevation_rad, p.culmination.elevation_rad);
        }
        const double minutes = duration<double>(p.set.time - p.rise.time).count() / 60.0;
        EXPECT_GT(minutes, 0.0);
        EXPECT_LT(minutes, 11.0); // an overhead ISS pass above 10° lasts < ~8 min
        EXPECT_GE(deg(p.culmination.elevation_rad), 10.0);
        EXPECT_LE(deg(p.culmination.elevation_rad), 90.0);
        EXPECT_FALSE(p.starts_before_window);
    }
}

// A pass whose maximum is just above the threshold lasts seconds, far shorter than the
// 56 s grid step; refining every local maximum must still find it.
TEST(Passes, GrazingPassShorterThanTheGridStepIsFound) {
    PassOptions low;
    low.min_elevation_rad = 0.0;
    const PassSearch all = find_passes(iss(), kBoulder, kStart, kStart + hours{24}, low);
    ASSERT_FALSE(all.passes.empty());
    const Pass& lowest = *std::min_element(
        all.passes.begin(), all.passes.end(), [](const Pass& a, const Pass& b) {
            return a.culmination.elevation_rad < b.culmination.elevation_rad;
        });
    PassOptions grazing;
    grazing.min_elevation_rad = lowest.culmination.elevation_rad - 0.001 * kDegToRad;
    const PassSearch r = find_passes(iss(), kBoulder, lowest.rise.time - minutes{30},
                                     lowest.set.time + minutes{30}, grazing);
    ASSERT_EQ(r.passes.size(), 1u);
    const double seconds_up = duration<double>(r.passes[0].set.time - r.passes[0].rise.time).count();
    EXPECT_LT(seconds_up, r.step_s); // shorter than one grid step
    EXPECT_NEAR(duration<double>(r.passes[0].culmination.time - lowest.culmination.time).count(), 0.0, 0.5);
}

// A geostationary satellite over the observer's meridian never sets.
TEST(Passes, GeostationarySatelliteIsUpForTheWholeWindow) {
    MeanElements geo;
    geo.catalog_number = 99002;
    geo.epoch = to_julian_date(kStart);
    geo.mean_motion_rev_per_day = 1.00273791;
    geo.eccentricity = 0.0001;
    geo.inclination_deg = 0.01;
    // Place it over longitude 0 at epoch: true longitude Ω + ω + M = GMST.
    geo.mean_anomaly_deg = std::fmod(gmst_iau82(geo.epoch) * kRadToDeg, 360.0);
    const Observer equator(Geodetic::from_degrees(0.0, 0.0, 0.0));
    const PassSearch r = find_passes(Sgp4Propagator(geo), equator, kStart, kStart + hours{24});
    ASSERT_EQ(r.passes.size(), 1u);
    EXPECT_TRUE(r.passes[0].starts_before_window);
    EXPECT_TRUE(r.passes[0].ends_after_window);
    EXPECT_GT(deg(r.passes[0].culmination.elevation_rad), 89.0);
}

TEST(Passes, SearchStopsAtDecay) {
    const Sgp4Propagator minotaur(
        parse_tle("1 28872U 05037B   05333.02012661  .25992681  00000-0  24476-3 0  1534",
                  "2 28872  96.4736 157.9986 0303955 244.0492 110.6523 16.46015938 10708"));
    const UtcTime epoch = to_utc(minotaur.elements().epoch);
    const PassSearch r =
        find_passes(minotaur, Observer(Geodetic::from_degrees(0.0, 0.0, 0.0)), epoch, epoch + hours{24});
    EXPECT_EQ(r.status, Sgp4Status::decayed);
    ASSERT_TRUE(r.stopped_at.has_value());
    const double minutes_after_epoch = duration<double>(*r.stopped_at - epoch).count() / 60.0;
    EXPECT_GT(minutes_after_epoch, 50.0);
    EXPECT_LT(minutes_after_epoch, 60.0);
}

TEST(Passes, SunIsBelowTheHorizonAtLocalMidnight) {
    // Boulder at 07:00 UTC is ~midnight local (UTC−7): the Sun is far below the horizon.
    const UtcTime midnight = sys_days{year{2026} / November / 28} + hours{7};
    EXPECT_LT(deg(sun_look_angles(kBoulder, midnight).elevation_rad), -40.0);
    const UtcTime noon = sys_days{year{2026} / November / 28} + hours{19};
    EXPECT_GT(deg(sun_look_angles(kBoulder, noon).elevation_rad), 25.0); // late-Nov noon at 40°N
}

TEST(Passes, RejectsBadInput) {
    EXPECT_THROW((void)find_passes(iss(), kBoulder, kStart, kStart), InvalidArgumentError);
    EXPECT_THROW((void)find_passes(iss(), kBoulder, kStart, kStart + hours{24 * 32}),
                 InvalidArgumentError);
    PassOptions bad;
    bad.visibility_step_s = 0.1;
    EXPECT_THROW((void)find_passes(iss(), kBoulder, kStart, kStart + hours{1}, bad),
                 InvalidArgumentError);
}
