#include <astrovision/error.hpp>
#include <astrovision/tle.hpp>

#include <cctype>
#include <charconv>
#include <cmath>
#include <string>
#include <system_error>

namespace astrovision {

namespace {

constexpr std::size_t kTleLineLength = 69;

/// Location of a field, for error messages.
struct Field {
    int line;
    std::size_t first_col; // 1-based, inclusive
    std::size_t last_col;  // 1-based, inclusive
    const char* name;
};

/// Printable rendering of untrusted text for error messages.
std::string printable(std::string_view text) {
    std::string out;
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (u >= 0x20 && u < 0x7f) {
            out.push_back(c);
        } else {
            out += '?';
        }
    }
    return out;
}

[[noreturn]] void fail(const Field& f, std::string_view text, const std::string& why) {
    throw ParseError("TLE line " + std::to_string(f.line) + ", columns " +
                     std::to_string(f.first_col) + "-" + std::to_string(f.last_col) + " (" +
                     f.name + "): " + why + " in '" + printable(text) + "'");
}

std::string_view slice(std::string_view line, const Field& f) {
    return line.substr(f.first_col - 1, f.last_col - f.first_col + 1);
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && s.front() == ' ') {
        s.remove_prefix(1);
    }
    while (!s.empty() && s.back() == ' ') {
        s.remove_suffix(1);
    }
    return s;
}

bool all_digits(std::string_view s) {
    for (const char c : s) {
        if (c < '0' || c > '9') {
            return false;
        }
    }
    return !s.empty();
}

/// Correctly rounded decimal → double (same result as strtod/sscanf for these inputs).
double to_double(std::string_view text, const Field& f, std::string_view original) {
    double value = 0.0;
    const char* first = text.data();
    const char* last = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(first, last, value, std::chars_format::fixed);
    if (ec != std::errc{} || ptr != last) {
        fail(f, original, "invalid number");
    }
    return value;
}

/// A plain decimal field such as " 34.2682" or "-.00000084". Leading/trailing blanks allowed.
double parse_decimal(std::string_view line, const Field& f) {
    const std::string_view raw = slice(line, f);
    std::string_view s = trim(raw);
    if (s.empty()) {
        fail(f, raw, "missing value");
    }
    double sign = 1.0;
    if (s.front() == '-' || s.front() == '+') {
        sign = s.front() == '-' ? -1.0 : 1.0;
        s.remove_prefix(1);
    }
    // Require at least one digit and only digits plus at most one '.'.
    bool seen_dot = false;
    bool seen_digit = false;
    for (const char c : s) {
        if (c == '.' && !seen_dot) {
            seen_dot = true;
        } else if (c >= '0' && c <= '9') {
            seen_digit = true;
        } else {
            fail(f, raw, "invalid number");
        }
    }
    if (!seen_digit) {
        fail(f, raw, "invalid number");
    }
    return sign * to_double(s, f, raw);
}

/// An unsigned integer field; all-blank yields `blank_value`.
std::int64_t parse_unsigned(std::string_view line, const Field& f, std::int64_t blank_value) {
    const std::string_view raw = slice(line, f);
    const std::string_view s = trim(raw);
    if (s.empty()) {
        return blank_value;
    }
    if (!all_digits(s)) {
        fail(f, raw, "expected digits");
    }
    std::int64_t value = 0;
    std::from_chars(s.data(), s.data() + s.size(), value);
    return value;
}

/// The TLE "exponential" field: [sign][5 mantissa digits with implied leading "0."][sign][digit],
/// e.g. " 28098-4" = 0.28098e-4 and "-13525-3" = -0.13525e-3.
///
/// To be bit-identical with Vallado's twoline2rv, which rewrites the field to "±.ddddd" and
/// reads it with sscanf before multiplying by pow(10, exponent), we parse "0.ddddd" with a
/// correctly rounded conversion and multiply by std::pow(10.0, exponent).
/// Blank mantissa digits are read as zeros, matching twoline2rv's handling of n̈/6.
double parse_exponential(std::string_view line, const Field& f) {
    const std::string_view raw = slice(line, f); // exactly 8 characters
    if (trim(raw).empty()) {
        return 0.0;
    }
    const char sign_char = raw[0];
    if (sign_char != ' ' && sign_char != '-' && sign_char != '+') {
        fail(f, raw, "invalid mantissa sign");
    }
    std::string mantissa = "0.";
    for (std::size_t i = 1; i <= 5; ++i) {
        const char c = raw[i];
        if (c == ' ') {
            mantissa.push_back('0');
        } else if (c >= '0' && c <= '9') {
            mantissa.push_back(c);
        } else {
            fail(f, raw, "invalid mantissa digit");
        }
    }
    const char exp_sign = raw[6];
    const char exp_digit = raw[7] == ' ' ? '0' : raw[7];
    if ((exp_sign != '-' && exp_sign != '+' && exp_sign != ' ') || exp_digit < '0' ||
        exp_digit > '9') {
        fail(f, raw, "invalid exponent");
    }
    const int exponent = (exp_sign == '-' ? -1 : 1) * (exp_digit - '0');
    const double magnitude = to_double(mantissa, f, raw) * std::pow(10.0, exponent);
    return sign_char == '-' ? -magnitude : magnitude;
}

void check_line(std::string_view line, char expected_number) {
    const Field whole{expected_number - '0', 1, kTleLineLength, "line"};
    if (line.size() < kTleLineLength) {
        fail(whole, line,
             "line is " + std::to_string(line.size()) + " characters, expected at least 69");
    }
    for (std::size_t i = kTleLineLength; i < line.size(); ++i) {
        if (line[i] != ' ' && line[i] != '\r' && line[i] != '\n' && line[i] != '\t') {
            fail(whole, line, "unexpected characters after column 69");
        }
    }
    if (line[0] != expected_number || line[1] != ' ') {
        fail({expected_number - '0', 1, 2, "line number"}, line.substr(0, 2),
             std::string("expected '") + expected_number + " '");
    }
}

void check_checksum(std::string_view line, int line_number) {
    const Field f{line_number, 69, 69, "checksum"};
    const char c = line[68];
    if (c < '0' || c > '9') {
        fail(f, line.substr(68, 1), "checksum is not a digit");
    }
    const int expected = tle_checksum(line);
    if (c - '0' != expected) {
        fail(f, line.substr(68, 1),
             "checksum mismatch (computed " + std::to_string(expected) + ")");
    }
}

} // namespace

int tle_checksum(std::string_view line) {
    if (line.size() < 68) {
        throw ParseError("TLE checksum requires at least 68 characters");
    }
    int sum = 0;
    for (std::size_t i = 0; i < 68; ++i) {
        const char c = line[i];
        if (c >= '0' && c <= '9') {
            sum += c - '0';
        } else if (c == '-') {
            sum += 1;
        }
    }
    return sum % 10;
}

std::uint32_t decode_alpha5(std::string_view field) {
    const Field f{0, 3, 7, "catalogue number"};
    if (field.size() != 5) {
        fail(f, field, "expected 5 characters");
    }
    const char lead = field[0];
    const std::string_view rest = field.substr(1);
    if (lead >= 'A' && lead <= 'Z') {
        if (lead == 'I' || lead == 'O' || !all_digits(rest)) {
            fail(f, field, "invalid Alpha-5 catalogue number");
        }
        // A=10, B=11, ..., H=17, J=18, ..., N=22, P=23, ..., Z=33 (I and O skipped).
        int value = lead - 'A' + 10;
        if (lead > 'I') {
            --value;
        }
        if (lead > 'O') {
            --value;
        }
        return static_cast<std::uint32_t>(value) * 10000u +
               static_cast<std::uint32_t>(std::stoul(std::string(rest)));
    }
    const std::string_view digits = trim(field);
    if (!all_digits(digits)) {
        fail(f, field, "invalid catalogue number");
    }
    return static_cast<std::uint32_t>(std::stoul(std::string(digits)));
}

MeanElements parse_tle(std::string_view line1, std::string_view line2,
                       const TleParseOptions& options) {
    check_line(line1, '1');
    check_line(line2, '2');
    if (options.verify_checksum) {
        check_checksum(line1, 1);
        check_checksum(line2, 2);
    }

    MeanElements el;

    // ---- Line 1 -----------------------------------------------------------------------
    try {
        el.catalog_number = decode_alpha5(line1.substr(2, 5));
    } catch (const ParseError&) {
        fail({1, 3, 7, "catalogue number"}, line1.substr(2, 5), "invalid catalogue number");
    }
    const char cls = line1[7];
    if (cls == ' ' || cls == 'U') {
        el.classification = 'U'; // twoline2rv treats a blank classification as 'U'
    } else if (cls == 'C' || cls == 'S') {
        el.classification = cls;
    } else {
        fail({1, 8, 8, "classification"}, line1.substr(7, 1), "expected U, C or S");
    }
    el.international_designator = normalize_international_designator(line1.substr(9, 8));

    // Epoch: two-digit year (57-99 → 1957-1999, 00-56 → 2000-2056) and day of year with
    // fraction (day 1.0 = Jan 1, 0h UTC). Integer and fractional parts are parsed
    // separately so the day fraction keeps full double precision.
    const Field year_field{1, 19, 20, "epoch year"};
    const std::string_view year_text = line1.substr(18, 2);
    if (!all_digits(year_text)) {
        fail(year_field, year_text, "expected two digits");
    }
    const int yy = (year_text[0] - '0') * 10 + (year_text[1] - '0');
    const int year = yy < 57 ? 2000 + yy : 1900 + yy;

    const Field day_field{1, 21, 32, "epoch day"};
    const std::string_view day_raw = line1.substr(20, 12);
    const std::string_view day_text = trim(day_raw);
    const std::size_t dot = day_text.find('.');
    const std::string_view day_int_text = day_text.substr(0, dot);
    const std::string_view day_frac_text =
        dot == std::string_view::npos ? std::string_view{} : day_text.substr(dot + 1);
    if (!all_digits(day_int_text) || (!day_frac_text.empty() && !all_digits(day_frac_text))) {
        fail(day_field, day_raw, "invalid day of year");
    }
    const int day_of_year = std::stoi(std::string(day_int_text));
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    if (day_of_year < 1 || day_of_year > (leap ? 366 : 365)) {
        fail(day_field, day_raw, "day of year out of range");
    }
    const double day_fraction =
        day_frac_text.empty() ? 0.0
                              : to_double("0." + std::string(day_frac_text), day_field, day_raw);
    const JulianDate jan1 = to_julian_date(year, 1, 1);
    el.epoch = JulianDate{jan1.whole + static_cast<double>(day_of_year - 1), day_fraction};

    el.mean_motion_dot = parse_decimal(line1, {1, 34, 43, "mean motion dot / 2"});
    el.mean_motion_ddot = parse_exponential(line1, {1, 45, 52, "mean motion ddot / 6"});
    el.bstar = parse_exponential(line1, {1, 54, 61, "B*"});
    el.ephemeris_type = static_cast<int>(parse_unsigned(line1, {1, 63, 63, "ephemeris type"}, 0));
    el.element_set_number =
        static_cast<int>(parse_unsigned(line1, {1, 65, 68, "element set number"}, 0));

    // ---- Line 2 -----------------------------------------------------------------------
    std::uint32_t catalog2 = 0;
    try {
        catalog2 = decode_alpha5(line2.substr(2, 5));
    } catch (const ParseError&) {
        fail({2, 3, 7, "catalogue number"}, line2.substr(2, 5), "invalid catalogue number");
    }
    if (catalog2 != el.catalog_number) {
        fail({2, 3, 7, "catalogue number"}, line2.substr(2, 5),
             "does not match line 1 (" + std::to_string(el.catalog_number) + ")");
    }
    el.inclination_deg = parse_decimal(line2, {2, 9, 16, "inclination"});
    el.raan_deg = parse_decimal(line2, {2, 18, 25, "RAAN"});

    // Eccentricity has an implied leading "0."; twoline2rv reads blanks as zeros.
    const Field ecc_field{2, 27, 33, "eccentricity"};
    std::string ecc_text = "0.";
    for (const char c : slice(line2, ecc_field)) {
        if (c == ' ') {
            ecc_text.push_back('0');
        } else if (c >= '0' && c <= '9') {
            ecc_text.push_back(c);
        } else {
            fail(ecc_field, slice(line2, ecc_field), "expected digits");
        }
    }
    el.eccentricity = to_double(ecc_text, ecc_field, slice(line2, ecc_field));

    el.arg_perigee_deg = parse_decimal(line2, {2, 35, 42, "argument of perigee"});
    el.mean_anomaly_deg = parse_decimal(line2, {2, 44, 51, "mean anomaly"});
    el.mean_motion_rev_per_day = parse_decimal(line2, {2, 53, 63, "mean motion"});
    el.revolution_number = parse_unsigned(line2, {2, 64, 68, "revolution number"}, 0);

    validate(el);
    return el;
}

} // namespace astrovision
