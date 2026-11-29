#include <astrovision/batch.hpp>
#include <astrovision/tle.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

using namespace astrovision;
using namespace std::chrono;

namespace {

// ISS (CelesTrak fixture, 2026-11-28) and a deep-space Molniya case from SGP4-VER.TLE.
const std::vector<std::pair<std::string, std::string>> kTles = {
    {"1 25544U 98067A   26332.04031741  .00004674  00000+0  90938-4 0  9999",
     "2 25544  51.6312 209.2135 0007395  72.8625 287.3173 15.49639368597158"},
    {"1 08195U 75081A   06176.33215444  .00000099  00000-0  11873-3 0   813",
     "2 08195  64.1586 279.0717 6877146 264.7651  20.2257  2.00491383225656"},
    // MINOTAUR R/B from SGP4-VER.TLE: decays within 60 minutes of its epoch.
    {"1 28872U 05037B   05333.02012661  .25992681  00000-0  24476-3 0  1534",
     "2 28872  96.4736 157.9986 0303955 244.0492 110.6523 16.46015938 10708"},
};

std::vector<Sgp4Propagator> propagators() {
    std::vector<Sgp4Propagator> out;
    for (const auto& [l1, l2] : kTles) {
        out.emplace_back(parse_tle(l1, l2));
    }
    return out;
}

} // namespace

TEST(PropagatorBatch, BitIdenticalToPerSatelliteCalls) {
    const PropagatorBatch batch(propagators());
    ASSERT_EQ(batch.size(), 3u);
    const auto props = propagators();
    FrameOptions options;
    options.eop.ut1_minus_utc_s = -0.2;
    options.eop.polar_motion_x_rad = 1e-6;
    options.eop.polar_motion_y_rad = 2e-6;

    for (const UtcTime t : {UtcTime{sys_days{year{2026} / November / 28} + hours{12}},
                            UtcTime{sys_days{year{2006} / June / 25} + hours{8}}}) {
        const BatchPositions got = batch.positions_at(t, options);
        for (std::size_t i = 0; i < props.size(); ++i) {
            const Sgp4Sample s = props[i].propagate_checked(t);
            ASSERT_EQ(got.status[i], s.status);
            if (!s.ok()) {
                EXPECT_TRUE(std::isnan(got.position_itrf_km[i].x));
                EXPECT_TRUE(std::isnan(got.geodetic[i].latitude_rad));
                continue;
            }
            const EcefState e = teme_to_ecef(s.state, t, options);
            const Geodetic g = ecef_to_geodetic(e.position_km);
            EXPECT_EQ(got.position_itrf_km[i], e.position_km);
            EXPECT_EQ(got.velocity_itrf_km_s[i], e.velocity_km_s);
            EXPECT_EQ(got.geodetic[i].latitude_rad, g.latitude_rad);
            EXPECT_EQ(got.geodetic[i].longitude_rad, g.longitude_rad);
            EXPECT_EQ(got.geodetic[i].height_km, g.height_km);
        }
    }
}

TEST(PropagatorBatch, FailuresKeepTheirStatusAndPosition) {
    const PropagatorBatch batch(propagators());
    // A day after the MINOTAUR epoch: decayed. The other two are fine.
    const UtcTime t = sys_days{year{2005} / November / 30} + hours{1};
    const BatchPositions got = batch.positions_at(t);
    EXPECT_EQ(got.status[2], Sgp4Status::decayed);
    EXPECT_TRUE(std::isnan(got.position_itrf_km[2].y));
    EXPECT_EQ(got.status.size(), 3u);
}

TEST(PropagatorBatch, EmptyBatch) {
    const PropagatorBatch batch({});
    EXPECT_EQ(batch.size(), 0u);
    EXPECT_TRUE(batch.positions_at(UtcTime{}).status.empty());
}

// Raw SGP4 reports MINOTAUR R/B (SGP4-VER 28872) decayed from ~54 min, but "ok" again at
// 120 and 1470 min, with meaningless positions. Checked propagation keeps the failure.
TEST(CheckedPropagation, FailureIsPermanent) {
    const Sgp4Propagator p(parse_tle(kTles[2].first, kTles[2].second));
    ASSERT_TRUE(p.propagate(120.0).ok()); // the raw model's spurious recovery
    ASSERT_TRUE(p.propagate(1470.0).ok());
    for (const double t : {54.0, 60.0, 120.0, 1440.0, 1470.0, 10000.0}) {
        EXPECT_EQ(p.propagate_checked(t).status, Sgp4Status::decayed) << t;
    }
    // Before the decay, checked equals raw bit for bit.
    for (const double t : {0.0, 10.0, 30.0, 50.0}) {
        const Sgp4Sample raw = p.propagate(t);
        const Sgp4Sample checked = p.propagate_checked(t);
        ASSERT_TRUE(raw.ok());
        EXPECT_EQ(checked.status, raw.status);
        EXPECT_EQ(checked.state.position_km, raw.state.position_km);
    }
}

TEST(CheckedPropagation, ResultDoesNotDependOnQueryOrder) {
    const Sgp4Propagator fresh_a(parse_tle(kTles[2].first, kTles[2].second));
    const Sgp4Propagator fresh_b(parse_tle(kTles[2].first, kTles[2].second));
    (void)fresh_a.propagate_checked(1000.0); // scan far first
    for (const double t : {20.0, 53.0, 120.0}) {
        EXPECT_EQ(fresh_a.propagate_checked(t).status, fresh_b.propagate_checked(t).status) << t;
    }
}

TEST(CheckedPropagation, StepIsAnEighthOfThePeriod) {
    const Sgp4Propagator iss(parse_tle(kTles[0].first, kTles[0].second));
    EXPECT_NEAR(iss.failure_scan_step_min(), iss.mean_orbit().period_min / 8.0, 1e-12);
    EXPECT_NEAR(iss.failure_scan_step_min(), 11.6, 0.1);
    const Sgp4Propagator molniya(parse_tle(kTles[1].first, kTles[1].second));
    EXPECT_NEAR(molniya.failure_scan_step_min(), molniya.mean_orbit().period_min / 8.0, 1e-12);
}
