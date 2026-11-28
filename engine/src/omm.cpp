#include <astrovision/error.hpp>
#include <astrovision/omm.hpp>

#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <system_error>

namespace astrovision {

namespace {

std::string printable(std::string_view text) {
    std::string out;
    for (const char c : text.substr(0, 64)) {
        const auto u = static_cast<unsigned char>(c);
        out.push_back(u >= 0x20 && u < 0x7f ? c : '?');
    }
    if (text.size() > 64) {
        out += "...";
    }
    return out;
}

[[noreturn]] void fail(std::string_view keyword, std::string_view value, const std::string& why) {
    throw ParseError("OMM " + std::string(keyword) + ": " + why + " in '" + printable(value) + "'");
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
        s.remove_suffix(1);
    }
    return s;
}

bool is_digit(char c) { return c >= '0' && c <= '9'; }

std::optional<std::string_view> find(const OmmFields& fields, std::string_view keyword) {
    const auto it = fields.find(keyword);
    if (it == fields.end()) {
        return std::nullopt;
    }
    return trim(it->second);
}

std::string_view require(const OmmFields& fields, std::string_view keyword) {
    const auto value = find(fields, keyword);
    if (!value || value->empty()) {
        throw ParseError("OMM: required keyword " + std::string(keyword) + " is missing");
    }
    return *value;
}

/// Strict decimal syntax: [+-] digits [. digits] [(e|E) [+-] digits], at least one mantissa
/// digit. Rejects nan/inf/hex and trailing junk before any conversion happens.
bool decimal_syntax(std::string_view s) {
    std::size_t i = 0;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) {
        ++i;
    }
    std::size_t mantissa_digits = 0;
    while (i < s.size() && is_digit(s[i])) {
        ++i;
        ++mantissa_digits;
    }
    if (i < s.size() && s[i] == '.') {
        ++i;
        while (i < s.size() && is_digit(s[i])) {
            ++i;
            ++mantissa_digits;
        }
    }
    if (mantissa_digits == 0) {
        return false;
    }
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
        ++i;
        if (i < s.size() && (s[i] == '+' || s[i] == '-')) {
            ++i;
        }
        std::size_t exponent_digits = 0;
        while (i < s.size() && is_digit(s[i])) {
            ++i;
            ++exponent_digits;
        }
        if (exponent_digits == 0) {
            return false;
        }
    }
    return i == s.size();
}

double to_double(std::string_view keyword, std::string_view value) {
    if (!decimal_syntax(value)) {
        fail(keyword, value, "invalid number");
    }
    // from_chars does not accept a leading '+'.
    std::string_view s = value;
    if (!s.empty() && s.front() == '+') {
        s.remove_prefix(1);
    }
    double out = 0.0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    if (ec != std::errc{} || ptr != s.data() + s.size() || !std::isfinite(out)) {
        fail(keyword, value, "number out of range");
    }
    return out;
}

double number(const OmmFields& fields, std::string_view keyword) {
    return to_double(keyword, require(fields, keyword));
}

double optional_number(const OmmFields& fields, std::string_view keyword, double fallback) {
    const auto value = find(fields, keyword);
    return value && !value->empty() ? to_double(keyword, *value) : fallback;
}

std::int64_t to_integer(std::string_view keyword, std::string_view value, std::int64_t min,
                        std::int64_t max) {
    std::int64_t out = 0;
    const auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), out);
    if (ec != std::errc{} || ptr != value.data() + value.size()) {
        fail(keyword, value, "expected an integer");
    }
    if (out < min || out > max) {
        fail(keyword, value,
             "out of range [" + std::to_string(min) + ", " + std::to_string(max) + "]");
    }
    return out;
}

std::int64_t optional_integer(const OmmFields& fields, std::string_view keyword,
                              std::int64_t fallback, std::int64_t min, std::int64_t max) {
    const auto value = find(fields, keyword);
    return value && !value->empty() ? to_integer(keyword, *value, min, max) : fallback;
}

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

void check_header(const OmmFields& fields, std::string_view keyword,
                  std::initializer_list<std::string_view> allowed, const char* meaning) {
    const auto value = find(fields, keyword);
    if (!value || value->empty()) {
        return; // absent: CelesTrak's JSON omits the header, and its content is implied
    }
    const std::string v = upper(*value);
    for (const auto a : allowed) {
        if (v == a) {
            return;
        }
    }
    if (keyword == "MEAN_ELEMENT_THEORY" && v.find("XP") != std::string::npos) {
        fail(keyword, *value, "SGP4-XP elements are fitted to a different theory and cannot "
                              "be propagated with SGP4");
    }
    fail(keyword, *value, std::string("unsupported: AstroVision requires ") + meaning);
}

/// Parses exactly `n` digits at `pos`, advancing it.
int fixed_digits(std::string_view s, std::size_t& pos, std::size_t n, std::string_view original) {
    if (pos + n > s.size()) {
        fail("EPOCH", original, "truncated date/time");
    }
    int v = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const char c = s[pos + i];
        if (!is_digit(c)) {
            fail("EPOCH", original, "expected a digit");
        }
        v = v * 10 + (c - '0');
    }
    pos += n;
    return v;
}

void expect(std::string_view s, std::size_t& pos, char c, std::string_view original) {
    if (pos >= s.size() || s[pos] != c) {
        fail("EPOCH", original, std::string("expected '") + c + "'");
    }
    ++pos;
}

} // namespace

JulianDate parse_ccsds_epoch(std::string_view text) {
    std::string_view s = trim(text);
    if (!s.empty() && (s.back() == 'Z' || s.back() == 'z')) {
        s.remove_suffix(1);
    }
    std::size_t pos = 0;
    const int year = fixed_digits(s, pos, 4, text);
    expect(s, pos, '-', text);

    // Calendar "MM-DD" or ordinal "DDD", told apart by where the 'T' sits.
    JulianDate day0{};
    const std::size_t t_pos = s.find('T', pos);
    if (t_pos == pos + 5) {
        const int month = fixed_digits(s, pos, 2, text);
        expect(s, pos, '-', text);
        const int day = fixed_digits(s, pos, 2, text);
        try {
            day0 = to_julian_date(year, month, day);
        } catch (const InvalidArgumentError&) {
            fail("EPOCH", text, "invalid calendar date");
        }
    } else if (t_pos == pos + 3) {
        const int doy = fixed_digits(s, pos, 3, text);
        const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
        if (doy < 1 || doy > (leap ? 366 : 365)) {
            fail("EPOCH", text, "day of year out of range");
        }
        day0 = to_julian_date(year, 1, 1);
        day0.whole += static_cast<double>(doy - 1);
    } else {
        fail("EPOCH", text, "expected YYYY-MM-DDThh:mm:ss or YYYY-DDDThh:mm:ss");
    }
    expect(s, pos, 'T', text);
    const int hour = fixed_digits(s, pos, 2, text);
    expect(s, pos, ':', text);
    const int minute = fixed_digits(s, pos, 2, text);
    expect(s, pos, ':', text);
    const int second = fixed_digits(s, pos, 2, text);
    if (hour > 23 || minute > 59) {
        fail("EPOCH", text, "time of day out of range");
    }
    if (second == 60) {
        fail("EPOCH", text, "leap-second epochs are not supported");
    }
    if (second > 59) {
        fail("EPOCH", text, "seconds out of range");
    }

    double fraction_of_second = 0.0;
    if (pos < s.size()) {
        expect(s, pos, '.', text);
        const std::string_view digits = s.substr(pos);
        if (digits.empty()) {
            fail("EPOCH", text, "missing fractional digits");
        }
        for (const char c : digits) {
            if (!is_digit(c)) {
                fail("EPOCH", text, "unexpected characters");
            }
        }
        // Correctly rounded "0.fff..." keeps µs/ns epochs exact to ~1e-17 day.
        fraction_of_second = to_double("EPOCH", "0." + std::string(digits));
    }

    const int whole_seconds = hour * 3600 + minute * 60 + second;
    return JulianDate{day0.whole,
                      (static_cast<double>(whole_seconds) + fraction_of_second) / 86400.0};
}

MeanElements parse_omm(const OmmFields& fields) {
    check_header(fields, "CENTER_NAME", {"EARTH"}, "CENTER_NAME = EARTH");
    check_header(fields, "REF_FRAME", {"TEME"}, "REF_FRAME = TEME (SGP4 mean elements)");
    check_header(fields, "TIME_SYSTEM", {"UTC"}, "TIME_SYSTEM = UTC");
    check_header(fields, "MEAN_ELEMENT_THEORY", {"SGP4", "SGP/SGP4"},
                 "MEAN_ELEMENT_THEORY = SGP4");

    MeanElements el;
    el.catalog_number = static_cast<std::uint32_t>(
        to_integer("NORAD_CAT_ID", require(fields, "NORAD_CAT_ID"), 1, 999'999'999));
    if (const auto id = find(fields, "OBJECT_ID")) {
        el.international_designator = normalize_international_designator(*id);
    }
    if (const auto cls = find(fields, "CLASSIFICATION_TYPE"); cls && !cls->empty()) {
        if (cls->size() != 1 || (upper(*cls) != "U" && upper(*cls) != "C" && upper(*cls) != "S")) {
            fail("CLASSIFICATION_TYPE", *cls, "expected U, C or S");
        }
        el.classification = upper(*cls)[0];
    }

    el.epoch = parse_ccsds_epoch(require(fields, "EPOCH"));
    el.mean_motion_rev_per_day = number(fields, "MEAN_MOTION");
    el.eccentricity = number(fields, "ECCENTRICITY");
    el.inclination_deg = number(fields, "INCLINATION");
    el.raan_deg = number(fields, "RA_OF_ASC_NODE");
    el.arg_perigee_deg = number(fields, "ARG_OF_PERICENTER");
    el.mean_anomaly_deg = number(fields, "MEAN_ANOMALY");
    el.bstar = number(fields, "BSTAR");
    el.mean_motion_dot = optional_number(fields, "MEAN_MOTION_DOT", 0.0);
    el.mean_motion_ddot = optional_number(fields, "MEAN_MOTION_DDOT", 0.0);

    el.ephemeris_type = static_cast<int>(optional_integer(fields, "EPHEMERIS_TYPE", 0, 0, 9));
    el.element_set_number =
        static_cast<int>(optional_integer(fields, "ELEMENT_SET_NO", 0, 0, 999'999'999));
    el.revolution_number = optional_integer(fields, "REV_AT_EPOCH", 0, 0,
                                            std::numeric_limits<std::int64_t>::max());

    validate(el);
    return el;
}

} // namespace astrovision
