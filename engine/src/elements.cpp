#include <astrovision/elements.hpp>
#include <astrovision/error.hpp>

#include <algorithm>
#include <cmath>
#include <string>

namespace astrovision {

namespace {

void require(bool condition, const char* field, double value, const char* expectation) {
    if (!condition) {
        throw InvalidElementsError(std::string(field) + " = " + std::to_string(value) +
                                   " is invalid: expected " + expectation);
    }
}

void require_angle(const char* field, double value) {
    require(std::isfinite(value) && value >= 0.0 && value <= 360.0, field, value, "[0, 360] deg");
}

} // namespace

void validate(const MeanElements& el) {
    require(std::isfinite(el.epoch.whole) && std::isfinite(el.epoch.fraction), "epoch",
            el.epoch.value(), "a finite Julian date");
    require(std::isfinite(el.mean_motion_rev_per_day) && el.mean_motion_rev_per_day > 0.0,
            "mean_motion", el.mean_motion_rev_per_day, "> 0 rev/day");
    require(std::isfinite(el.eccentricity) && el.eccentricity >= 0.0 && el.eccentricity < 1.0,
            "eccentricity", el.eccentricity, "[0, 1)");
    require(std::isfinite(el.inclination_deg) && el.inclination_deg >= 0.0 &&
                el.inclination_deg <= 180.0,
            "inclination", el.inclination_deg, "[0, 180] deg");
    require_angle("raan", el.raan_deg);
    require_angle("arg_perigee", el.arg_perigee_deg);
    require_angle("mean_anomaly", el.mean_anomaly_deg);
    require(std::isfinite(el.bstar), "bstar", el.bstar, "a finite value");
    require(std::isfinite(el.mean_motion_dot), "mean_motion_dot", el.mean_motion_dot,
            "a finite value");
    require(std::isfinite(el.mean_motion_ddot), "mean_motion_ddot", el.mean_motion_ddot,
            "a finite value");
    if (el.ephemeris_type == 4) {
        throw InvalidElementsError("ephemeris type 4 (SGP4-XP) element sets are fitted to a "
                                   "different theory and cannot be propagated with SGP4");
    }
    if (el.ephemeris_type != 0 && el.ephemeris_type != 2 && el.ephemeris_type != 3) {
        throw InvalidElementsError("ephemeris type " + std::to_string(el.ephemeris_type) +
                                   " is not an SGP4/SDP4 element set (expected 0, 2 or 3)");
    }
}

namespace {

bool is_blank(char c) { return c == ' ' || c == '\t'; }

std::string_view trim_blanks(std::string_view s) {
    while (!s.empty() && is_blank(s.front())) {
        s.remove_prefix(1);
    }
    while (!s.empty() && is_blank(s.back())) {
        s.remove_suffix(1);
    }
    return s;
}

bool digits(std::string_view s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}

bool piece(std::string_view s) {
    return !s.empty() && s.size() <= 3 &&
           std::all_of(s.begin(), s.end(), [](char c) { return c >= 'A' && c <= 'Z'; });
}

} // namespace

std::string normalize_international_designator(std::string_view text) {
    const std::string_view s = trim_blanks(text);
    if (s.empty() || s == "UNKNOWN") {
        return {};
    }
    // Canonical OMM form: YYYY-NNNP[PP]
    if (s.size() >= 10 && s[4] == '-' && digits(s.substr(0, 4)) && digits(s.substr(5, 3)) &&
        piece(s.substr(8))) {
        return std::string(s);
    }
    // TLE form: YYNNNP[PP]
    if (s.size() >= 6 && digits(s.substr(0, 2)) && digits(s.substr(2, 3)) && piece(s.substr(5))) {
        const int yy = (s[0] - '0') * 10 + (s[1] - '0');
        const int year = yy < 57 ? 2000 + yy : 1900 + yy;
        return std::to_string(year) + "-" + std::string(s.substr(2, 3)) + std::string(s.substr(5));
    }
    return std::string(s);
}

} // namespace astrovision
