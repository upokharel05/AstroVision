#include <astrovision/error.hpp>
#include <astrovision/tle.hpp>

#include <gtest/gtest.h>

#include <string>

using namespace astrovision;

namespace {
// ISS (ZARYA) example from CelesTrak's TLE format documentation.
const std::string kIss1 = "1 25544U 98067A   08264.51782528 -.00002182  00000-0 -11606-4 0  2927";
const std::string kIss2 = "2 25544  51.6416 247.4627 0006703 130.5360 325.0288 15.72125391563537";

/// Replaces columns [first, first+text.size()) (1-based) and fixes up the checksum.
std::string edit(std::string line, std::size_t first_col, const std::string& text,
                 bool fix_checksum = true) {
    line.replace(first_col - 1, text.size(), text);
    if (fix_checksum) {
        line[68] = static_cast<char>('0' + tle_checksum(line));
    }
    return line;
}

std::string parse_error_message(const std::string& l1, const std::string& l2) {
    try {
        (void)parse_tle(l1, l2);
    } catch (const ParseError& e) {
        return e.what();
    }
    return "<no ParseError>";
}
} // namespace

TEST(Tle, ParsesIssExampleFields) {
    const MeanElements el = parse_tle(kIss1, kIss2);
    EXPECT_EQ(el.catalog_number, 25544u);
    EXPECT_EQ(el.classification, 'U');
    EXPECT_EQ(el.international_designator, "1998-067A"); // normalised from "98067A"
    // 2008 day 264.51782528 = 2008-09-20 + 0.51782528 d; JD(2008-09-20 0h) = 2454729.5.
    EXPECT_DOUBLE_EQ(el.epoch.whole, 2454729.5);
    EXPECT_DOUBLE_EQ(el.epoch.fraction, 0.51782528);
    EXPECT_DOUBLE_EQ(el.mean_motion_dot, -0.00002182);
    EXPECT_DOUBLE_EQ(el.mean_motion_ddot, 0.0);
    EXPECT_DOUBLE_EQ(el.bstar, -0.11606e-4);
    EXPECT_EQ(el.ephemeris_type, 0);
    EXPECT_EQ(el.element_set_number, 292);
    EXPECT_DOUBLE_EQ(el.inclination_deg, 51.6416);
    EXPECT_DOUBLE_EQ(el.raan_deg, 247.4627);
    EXPECT_DOUBLE_EQ(el.eccentricity, 0.0006703);
    EXPECT_DOUBLE_EQ(el.arg_perigee_deg, 130.5360);
    EXPECT_DOUBLE_EQ(el.mean_anomaly_deg, 325.0288);
    EXPECT_DOUBLE_EQ(el.mean_motion_rev_per_day, 15.72125391);
    EXPECT_EQ(el.revolution_number, 56353);
}

TEST(Tle, ChecksumOfIssExample) {
    EXPECT_EQ(tle_checksum(kIss1), 7);
    EXPECT_EQ(tle_checksum(kIss2), 7);
}

TEST(Tle, TwoDigitYearPivotAt57) {
    const auto year_of = [](const std::string& yy) {
        const MeanElements el = parse_tle(edit(kIss1, 19, yy), kIss2);
        return el.epoch;
    };
    EXPECT_DOUBLE_EQ(year_of("57").whole, to_julian_date(1957, 9, 21).whole); // day 264 of 1957
    EXPECT_DOUBLE_EQ(year_of("56").whole, to_julian_date(2056, 9, 20).whole); // 2056 is leap
}

TEST(Tle, Alpha5CatalogueNumbers) {
    EXPECT_EQ(decode_alpha5("00005"), 5u);
    EXPECT_EQ(decode_alpha5("99999"), 99999u);
    EXPECT_EQ(decode_alpha5("A0000"), 100000u);
    EXPECT_EQ(decode_alpha5("H9999"), 179999u);
    EXPECT_EQ(decode_alpha5("J0000"), 180000u); // I skipped
    EXPECT_EQ(decode_alpha5("P0000"), 230000u); // O skipped
    EXPECT_EQ(decode_alpha5("Z9999"), 339999u);
    EXPECT_THROW((void)decode_alpha5("I0000"), ParseError);
    EXPECT_THROW((void)decode_alpha5("O1234"), ParseError);
    EXPECT_THROW((void)decode_alpha5("a0000"), ParseError);
    EXPECT_THROW((void)decode_alpha5("1234"), ParseError);

    const MeanElements el = parse_tle(edit(kIss1, 3, "T0002"), edit(kIss2, 3, "T0002"));
    EXPECT_EQ(el.catalog_number, 270002u);
}

TEST(Tle, ExponentialFields) {
    // Positive B*, explicit '+' exponent, negative n̈/6.
    const MeanElements el =
        parse_tle(edit(edit(kIss1, 54, " 28098-4"), 45, "-12345+1"), kIss2);
    EXPECT_DOUBLE_EQ(el.bstar, 0.28098e-4);
    EXPECT_DOUBLE_EQ(el.mean_motion_ddot, -1.2345);
}

TEST(Tle, ToleratesTrailingWhitespaceAndCarriageReturn) {
    EXPECT_NO_THROW((void)parse_tle(kIss1 + "\r", kIss2 + "   "));
}

TEST(Tle, BlankClassificationAndDesignator) {
    const MeanElements el = parse_tle(edit(edit(kIss1, 8, " "), 10, "        "), kIss2);
    EXPECT_EQ(el.classification, 'U');
    EXPECT_TRUE(el.international_designator.empty());
}

TEST(Tle, RejectsBadChecksumWithLocation) {
    const std::string bad = edit(kIss1, 69, "0", /*fix_checksum=*/false);
    const std::string msg = parse_error_message(bad, kIss2);
    EXPECT_NE(msg.find("line 1"), std::string::npos) << msg;
    EXPECT_NE(msg.find("checksum mismatch (computed 7)"), std::string::npos) << msg;
    TleParseOptions lenient;
    lenient.verify_checksum = false;
    EXPECT_NO_THROW((void)parse_tle(bad, kIss2, lenient));
}

TEST(Tle, RejectsMalformedFieldsWithColumnRange) {
    const std::string msg = parse_error_message(kIss1, edit(kIss2, 9, " 51.6x16"));
    EXPECT_NE(msg.find("line 2, columns 9-16 (inclination)"), std::string::npos) << msg;

    EXPECT_THROW((void)parse_tle(edit(kIss1, 54, "-1160A-4"), kIss2), ParseError);
    EXPECT_THROW((void)parse_tle(edit(kIss1, 21, "367.00000000"), kIss2), ParseError);
    EXPECT_THROW((void)parse_tle(edit(kIss1, 8, "X"), kIss2), ParseError);
}

TEST(Tle, RejectsStructuralProblems) {
    EXPECT_THROW((void)parse_tle(kIss1.substr(0, 68), kIss2), ParseError);        // too short
    EXPECT_THROW((void)parse_tle(kIss1, kIss2 + " 0.0 1440.0 60.0"), ParseError); // trailer
    EXPECT_THROW((void)parse_tle(kIss2, kIss1), ParseError);                      // swapped
    EXPECT_THROW((void)parse_tle(kIss1, edit(kIss2, 3, "25545")), ParseError);    // catnum
    EXPECT_THROW((void)parse_tle(kIss1, edit(kIss2, 1, "3")), ParseError);        // line no.
}

TEST(Tle, ErrorMessagesDoNotEchoControlCharacters) {
    std::string bad = kIss2;
    bad[10] = '\x1b';
    const std::string msg = parse_error_message(kIss1, bad);
    EXPECT_EQ(msg.find('\x1b'), std::string::npos);
}

TEST(Tle, RejectsPhysicallyInvalidElements) {
    // Inclination 181° is syntactically fine but outside [0, 180].
    EXPECT_THROW((void)parse_tle(kIss1, edit(kIss2, 9, "181.0000")), InvalidElementsError);
    // Zero mean motion.
    EXPECT_THROW((void)parse_tle(kIss1, edit(kIss2, 53, " 0.00000000")), InvalidElementsError);
}
