#pragma once
/// @file tle.hpp
/// Two-Line Element (TLE) parsing.
///
/// Format reference: CelesTrak, "NORAD Two-Line Element Set Format"
/// (https://celestrak.org/NORAD/documentation/tle-fmt.php), and the field handling of
/// Vallado's `twoline2rv` (AIAA 2006-6753). Columns are 1-based and inclusive:
///
///   Line 1                                Line 2
///   01      line number '1'               01      line number '2'
///   03-07   catalogue number (Alpha-5)    03-07   catalogue number
///   08      classification                09-16   inclination [deg]
///   10-17   international designator      18-25   RAAN [deg]
///   19-20   epoch year (57-99 → 19xx)     27-33   eccentricity (implied leading "0.")
///   21-32   epoch day of year + fraction  35-42   argument of perigee [deg]
///   34-43   ṅ/2 [rev/day²]                44-51   mean anomaly [deg]
///   45-52   n̈/6 [rev/day³], ±ddddd±e      53-63   mean motion [rev/day]
///   54-61   B* [1/ER], ±ddddd±e           64-68   revolution number at epoch
///   63      ephemeris type                69      checksum
///   65-68   element set number
///   69      checksum
///
/// Checksum: sum of all digits in columns 1-68, with '-' counting as 1, modulo 10.

#include <astrovision/elements.hpp>

#include <string_view>

namespace astrovision {

struct TleParseOptions {
    /// Verify the modulo-10 checksum in column 69 of both lines. Disable only for known
    /// hand-edited test data; real element sets always carry valid checksums.
    bool verify_checksum{true};
};

/// Parses a two-line element set into validated mean elements.
///
/// Both lines must be at least 69 characters. Anything after column 69 must be whitespace
/// (a trailing '\r' is tolerated). The catalogue numbers on the two lines must agree.
///
/// @throws ParseError naming the line, columns and field when the text is malformed.
/// @throws InvalidElementsError when the values are outside SGP4's domain (see validate()).
[[nodiscard]] MeanElements parse_tle(std::string_view line1, std::string_view line2,
                                     const TleParseOptions& options = {});

/// Computes the TLE checksum digit for columns 1-68 of `line`.
/// @throws ParseError if `line` is shorter than 68 characters.
[[nodiscard]] int tle_checksum(std::string_view line);

/// Decodes a 5-character TLE catalogue field, including the Alpha-5 extension
/// ("A0000" = 100000 ... "Z9999" = 339999; the letters I and O are not used).
/// @throws ParseError if the field is not a valid catalogue number.
[[nodiscard]] std::uint32_t decode_alpha5(std::string_view field);

} // namespace astrovision
