#include <astrovision/elements.hpp>
#include <astrovision/error.hpp>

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
}

} // namespace astrovision
