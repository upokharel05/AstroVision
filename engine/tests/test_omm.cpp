// OMM parsing tests. The ISS record below is copied verbatim from the CelesTrak fixture
// (engine/tests/data/celestrak, retrieved 2026-11-28), which carries the same element set
// in both TLE and OMM JSON form.

#include <astrovision/error.hpp>
#include <astrovision/omm.hpp>
#include <astrovision/sgp4.hpp>
#include <astrovision/tle.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <string>

using namespace astrovision;

namespace {

const std::string kIssTle1 = "1 25544U 98067A   26332.04031741  .00004674  00000+0  90938-4 0  9999";
const std::string kIssTle2 = "2 25544  51.6312 209.2135 0007395  72.8625 287.3173 15.49639368597158";

/// The same element set as CelesTrak OMM JSON, with values as the original decimal text
/// (what json.loads(parse_float=str, parse_int=str) yields).
OmmFields iss_omm() {
    return {{"OBJECT_NAME", "ISS (ZARYA)"},
            {"OBJECT_ID", "1998-067A"},
            {"EPOCH", "2026-11-28T00:58:03.424224"},
            {"MEAN_MOTION", "15.49639368"},
            {"ECCENTRICITY", "0.0007395"},
            {"INCLINATION", "51.6312"},
            {"RA_OF_ASC_NODE", "209.2135"},
            {"ARG_OF_PERICENTER", "72.8625"},
            {"MEAN_ANOMALY", "287.3173"},
            {"EPHEMERIS_TYPE", "0"},
            {"CLASSIFICATION_TYPE", "U"},
            {"NORAD_CAT_ID", "25544"},
            {"ELEMENT_SET_NO", "999"},
            {"REV_AT_EPOCH", "59715"},
            {"BSTAR", "9.0938e-5"},
            {"MEAN_MOTION_DOT", "4.674e-5"},
            {"MEAN_MOTION_DDOT", "0"}};
}

OmmFields with(OmmFields f, const std::string& key, const std::string& value) {
    f[key] = value;
    return f;
}

OmmFields without(OmmFields f, const std::string& key) {
    f.erase(key);
    return f;
}

std::string error_of(const OmmFields& f) {
    try {
        (void)parse_omm(f);
    } catch (const Error& e) {
        return e.what();
    }
    return "<no error>";
}

/// |a − b| in units of the spacing of doubles at |a|.
double ulp_distance(double a, double b) {
    const double ulp = std::nextafter(std::fabs(a), INFINITY) - std::fabs(a);
    return std::fabs(a - b) / ulp;
}

} // namespace

TEST(Omm, ParsesCelestrakIssRecord) {
    const MeanElements el = parse_omm(iss_omm());
    EXPECT_EQ(el.catalog_number, 25544u);
    EXPECT_EQ(el.international_designator, "1998-067A");
    EXPECT_EQ(el.classification, 'U');
    EXPECT_DOUBLE_EQ(el.epoch.whole, to_julian_date(2026, 11, 28).whole);
    EXPECT_NEAR(el.epoch.fraction * 86400.0, 3483.424224, 1e-9); // 00:58:03.424224
    EXPECT_DOUBLE_EQ(el.mean_motion_rev_per_day, 15.49639368);
    EXPECT_DOUBLE_EQ(el.bstar, 9.0938e-5);
    EXPECT_EQ(el.element_set_number, 999);
    EXPECT_EQ(el.revolution_number, 59715);
}

// The same GP element set in two formats must give the same elements and the same orbit.
// Expected differences, derived from the formats:
//   * epoch: TLE day-of-year 332.04031741 has 1e-8 day = 0.864 ms resolution, so its fraction
//     is a multiple of 0.864 ms, which OMM prints exactly with 6 decimals (00:58:03.424224).
//     The doubles come from different arithmetic and may differ by an ulp (~1e-17 day).
//   * B*: TLE " 90938-4" becomes 0.90938·10⁻⁴ via pow(10, e); OMM "9.0938e-5" is a direct
//     conversion. These may also differ by an ulp.
//   * Every other field is the same decimal text in both, so equal bit for bit.
TEST(Omm, AgreesWithTheSameElementSetAsTle) {
    const MeanElements tle = parse_tle(kIssTle1, kIssTle2);
    const MeanElements omm = parse_omm(iss_omm());

    EXPECT_EQ(omm.catalog_number, tle.catalog_number);
    EXPECT_EQ(omm.international_designator, tle.international_designator);
    EXPECT_EQ(omm.mean_motion_rev_per_day, tle.mean_motion_rev_per_day);
    EXPECT_EQ(omm.eccentricity, tle.eccentricity);
    EXPECT_EQ(omm.inclination_deg, tle.inclination_deg);
    EXPECT_EQ(omm.raan_deg, tle.raan_deg);
    EXPECT_EQ(omm.arg_perigee_deg, tle.arg_perigee_deg);
    EXPECT_EQ(omm.mean_anomaly_deg, tle.mean_anomaly_deg);
    EXPECT_EQ(omm.mean_motion_dot, tle.mean_motion_dot);
    EXPECT_EQ(omm.epoch.whole, tle.epoch.whole);
    EXPECT_LE(std::fabs(omm.epoch.fraction - tle.epoch.fraction), 2e-17); // ≤ 2 ulp near 0.04
    EXPECT_LE(ulp_distance(omm.bstar, tle.bstar), 2.0);

    // The same orbit: 1e-17 day of epoch difference moves the satellite by
    // 7.7 km/s · 1e-12 s ≈ 1e-11 km.
    const Sgp4Propagator a(tle);
    const Sgp4Propagator b(omm);
    for (double t = -1440.0; t <= 3 * 1440.0; t += 97.0) {
        const Sgp4Sample sa = a.propagate(t);
        const Sgp4Sample sb = b.propagate(t);
        ASSERT_TRUE(sa.ok() && sb.ok());
        EXPECT_LE(norm(sa.state.position_km - sb.state.position_km), 1e-9) << "t=" << t;
    }
}

TEST(Omm, NineDigitCatalogueNumbersThatTlesCannotHold) {
    // SHENZHOU-24 from the same CelesTrak fixture: catalogue number 101512 > 99999, absent
    // from the TLE file.
    const MeanElements el = parse_omm(with(with(iss_omm(), "NORAD_CAT_ID", "101512"), "OBJECT_ID",
                                           "2026-266A"));
    EXPECT_EQ(el.catalog_number, 101512u);
    EXPECT_NO_THROW(Sgp4Propagator{el});
    EXPECT_EQ(parse_omm(with(iss_omm(), "NORAD_CAT_ID", "999999999")).catalog_number, 999999999u);
    EXPECT_THROW((void)parse_omm(with(iss_omm(), "NORAD_CAT_ID", "1000000000")), ParseError);
    EXPECT_THROW((void)parse_omm(with(iss_omm(), "NORAD_CAT_ID", "0")), ParseError);
}

TEST(Omm, EpochForms) {
    const JulianDate cal = parse_ccsds_epoch("2026-11-28T00:58:03.424224");
    const JulianDate ordinal = parse_ccsds_epoch("2026-332T00:58:03.424224"); // Nov 28 = day 332
    EXPECT_EQ(cal, ordinal);
    EXPECT_EQ(parse_ccsds_epoch("2026-11-28T00:58:03.424224Z"), cal);
    EXPECT_EQ(parse_ccsds_epoch("  2026-11-28T00:58:03.424224  "), cal);
    EXPECT_DOUBLE_EQ(parse_ccsds_epoch("2000-01-01T12:00:00").value(), 2451545.0);
    // Nanosecond digits survive: 1 ns = 1.157e-14 day, resolved to within one ulp of the
    // day fraction (5.6e-17 at 0.25, i.e. ~0.5% of a nanosecond).
    const JulianDate a = parse_ccsds_epoch("2026-11-28T06:00:00.000000000");
    const JulianDate b = parse_ccsds_epoch("2026-11-28T06:00:00.000000001");
    const double ulp_at_quarter = std::nextafter(0.25, 1.0) - 0.25;
    EXPECT_NEAR(b.days_since(a), 1e-9 / 86400.0, ulp_at_quarter);
    EXPECT_EQ(parse_ccsds_epoch("2024-366T00:00:00").whole, to_julian_date(2024, 12, 31).whole);
}

TEST(Omm, RejectsMalformedEpochs) {
    for (const char* bad : {"2026-11-28", "2026-11-28 00:58:03", "2026-13-01T00:00:00",
                            "2026-02-29T00:00:00", "2026-367T00:00:00", "2025-366T00:00:00",
                            "2026-11-28T24:00:00", "2026-11-28T00:60:00", "2026-11-28T00:00:00.",
                            "2026-11-28T00:00:00.5x", "26-11-28T00:00:00", ""}) {
        EXPECT_THROW((void)parse_ccsds_epoch(bad), ParseError) << bad;
    }
    try {
        (void)parse_ccsds_epoch("2016-12-31T23:59:60.5");
        FAIL();
    } catch (const ParseError& e) {
        EXPECT_NE(std::string(e.what()).find("leap-second"), std::string::npos);
    }
}

TEST(Omm, RejectsMissingAndMalformedValues) {
    EXPECT_NE(error_of(without(iss_omm(), "MEAN_MOTION")).find("MEAN_MOTION is missing"),
              std::string::npos);
    EXPECT_NE(error_of(with(iss_omm(), "BSTAR", "")).find("BSTAR is missing"), std::string::npos);
    for (const char* bad : {"nan", "inf", "-inf", "0x1p-3", "1e", "1.2.3", "1,5", "--1", "e5",
                            "15.4 rev/day"}) {
        EXPECT_NE(error_of(with(iss_omm(), "MEAN_MOTION", bad)).find("invalid number"),
                  std::string::npos)
            << bad;
    }
    EXPECT_NE(error_of(with(iss_omm(), "BSTAR", "1e400")).find("out of range"), std::string::npos);
    EXPECT_THROW((void)parse_omm(with(iss_omm(), "REV_AT_EPOCH", "12.5")), ParseError);
    EXPECT_THROW((void)parse_omm(with(iss_omm(), "CLASSIFICATION_TYPE", "X")), ParseError);
    // Optional keywords may be absent.
    EXPECT_NO_THROW(
        (void)parse_omm(without(without(without(iss_omm(), "MEAN_MOTION_DOT"), "REV_AT_EPOCH"),
                                "OBJECT_ID")));
    EXPECT_NO_THROW((void)parse_omm(with(iss_omm(), "BSTAR", "+9.0938E-05")));
}

TEST(Omm, RejectsOtherFramesTheoriesAndTimeSystems) {
    EXPECT_NO_THROW((void)parse_omm(with(with(with(with(iss_omm(), "CENTER_NAME", "EARTH"),
                                                   "REF_FRAME", "TEME"),
                                              "TIME_SYSTEM", "UTC"),
                                         "MEAN_ELEMENT_THEORY", "SGP4")));
    EXPECT_NO_THROW((void)parse_omm(with(iss_omm(), "MEAN_ELEMENT_THEORY", "SGP/SGP4")));
    EXPECT_NE(error_of(with(iss_omm(), "MEAN_ELEMENT_THEORY", "SGP4-XP")).find("SGP4-XP"),
              std::string::npos);
    EXPECT_THROW((void)parse_omm(with(iss_omm(), "MEAN_ELEMENT_THEORY", "DSST")), ParseError);
    EXPECT_THROW((void)parse_omm(with(iss_omm(), "REF_FRAME", "GCRF")), ParseError);
    EXPECT_THROW((void)parse_omm(with(iss_omm(), "CENTER_NAME", "MOON")), ParseError);
    EXPECT_THROW((void)parse_omm(with(iss_omm(), "TIME_SYSTEM", "TAI")), ParseError);
}

TEST(Omm, RejectsSgp4XpEphemerisTypeInBothFormats) {
    const std::string msg = error_of(with(iss_omm(), "EPHEMERIS_TYPE", "4"));
    EXPECT_NE(msg.find("SGP4-XP"), std::string::npos) << msg;
    // TLE column 63 = '4' (fix the checksum so only the ephemeris type is wrong).
    std::string l1 = kIssTle1;
    l1[62] = '4';
    l1[68] = static_cast<char>('0' + tle_checksum(l1));
    EXPECT_THROW((void)parse_tle(l1, kIssTle2), InvalidElementsError);
    EXPECT_THROW((void)parse_omm(with(iss_omm(), "EPHEMERIS_TYPE", "1")), InvalidElementsError);
}

TEST(Omm, RejectsOutOfDomainElements) {
    EXPECT_THROW((void)parse_omm(with(iss_omm(), "ECCENTRICITY", "1.0")), InvalidElementsError);
    EXPECT_THROW((void)parse_omm(with(iss_omm(), "INCLINATION", "-0.1")), InvalidElementsError);
    EXPECT_THROW((void)parse_omm(with(iss_omm(), "MEAN_MOTION", "0")), InvalidElementsError);
}

TEST(InternationalDesignator, NormalisesTleAndOmmForms) {
    EXPECT_EQ(normalize_international_designator("98067A  "), "1998-067A");
    EXPECT_EQ(normalize_international_designator("98067XT "), "1998-067XT");
    EXPECT_EQ(normalize_international_designator("26266A"), "2026-266A");
    EXPECT_EQ(normalize_international_designator("57001ABC"), "1957-001ABC");
    EXPECT_EQ(normalize_international_designator("1998-067A"), "1998-067A");
    EXPECT_EQ(normalize_international_designator("   "), "");
    EXPECT_EQ(normalize_international_designator("UNKNOWN"), "");
    EXPECT_EQ(normalize_international_designator("weird"), "weird"); // kept, not fatal
}
