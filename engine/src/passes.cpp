#include <astrovision/constants.hpp>
#include <astrovision/error.hpp>
#include <astrovision/passes.hpp>
#include <astrovision/sun.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>

namespace astrovision {

namespace {

using std::chrono::nanoseconds;

constexpr double kRootToleranceS = 1e-3;   // rise/set to 1 ms
constexpr double kMaxToleranceS = 1e-2;    // culmination time to 10 ms (elevation is flat there)
constexpr double kMaxWindowS = 31.0 * 86400.0;

UtcTime at(UtcTime start, double seconds) {
    return start + nanoseconds{std::llround(seconds * 1e9)};
}

/// One evaluation of the geometry at `start + s`.
struct Sample {
    bool ok{false};
    Sgp4Status status{Sgp4Status::ok};
    LookAngles look{};
    EcefState itrf{};
    TemeEcefTransform transform;
};

class Evaluator {
public:
    Evaluator(const Sgp4Propagator& prop, const Observer& obs, UtcTime start,
              const PassOptions& options)
        : prop_(prop), obs_(obs), start_(start), options_(options) {}

    Sample sample(double s) const {
        const UtcTime t = at(start_, s);
        Sample out{false, Sgp4Status::ok, {}, {}, TemeEcefTransform(t, options_.frame)};
        const Sgp4Sample sgp = prop_.propagate_checked(t);
        out.status = sgp.status;
        if (!sgp.ok()) {
            return out;
        }
        out.ok = true;
        out.itrf = out.transform.to_ecef(sgp.state);
        out.look = look_angles(obs_, out.itrf);
        return out;
    }

    /// f(s) = elevation − min_elevation; −∞ where SGP4 has failed.
    double f(double s) const {
        const Sample x = sample(s);
        return x.ok ? x.look.elevation_rad - options_.min_elevation_rad
                    : -std::numeric_limits<double>::infinity();
    }

    PassPoint point(double s) const {
        const Sample x = sample(s);
        return PassPoint{at(start_, s), x.look.azimuth_rad, x.look.elevation_rad, x.look.range_km};
    }

    UtcTime time(double s) const { return at(start_, s); }

private:
    const Sgp4Propagator& prop_;
    const Observer& obs_;
    UtcTime start_;
    const PassOptions& options_;
};

/// Crossing of f from ≤ 0 at `below` to > 0 at `above` (either order), to kRootToleranceS.
double bisect(const Evaluator& e, double below, double above) {
    while (std::fabs(above - below) > kRootToleranceS) {
        const double mid = 0.5 * (below + above);
        if (e.f(mid) > 0.0) {
            above = mid;
        } else {
            below = mid;
        }
    }
    return 0.5 * (below + above);
}

/// Maximum of f on [a, b] by golden-section search (f unimodal on a grid cell).
double golden_max(const Evaluator& e, double a, double b) {
    constexpr double kInvPhi = 0.6180339887498949;
    double c = b - kInvPhi * (b - a);
    double d = a + kInvPhi * (b - a);
    double fc = e.f(c);
    double fd = e.f(d);
    while (b - a > kMaxToleranceS) {
        if (fc > fd) {
            b = d;
            d = c;
            fd = fc;
            c = b - kInvPhi * (b - a);
            fc = e.f(c);
        } else {
            a = c;
            c = d;
            fc = fd;
            d = a + kInvPhi * (b - a);
            fd = e.f(d);
        }
    }
    return 0.5 * (a + b);
}

void assess_visibility(const Evaluator& e, const Observer& obs, const PassOptions& options,
                       double rise_s, double set_s, Pass& pass) {
    const auto visible_at = [&](double s) {
        const Sample x = e.sample(s);
        if (!x.ok || x.look.elevation_rad < options.min_elevation_rad) {
            return false;
        }
        const UtcTime t = e.time(s);
        const Vec3 sun_teme = sun_position_mod_km(ut1_julian_date(t, options.frame.eop.ut1_minus_utc_s));
        const Vec3 sun_itrf = x.transform.to_ecef({sun_teme, {0.0, 0.0, 0.0}}).position_km;
        if (!is_sunlit(x.itrf.position_km, sun_itrf)) {
            return false;
        }
        const double sun_elevation = look_angles(obs, {sun_itrf, {0.0, 0.0, 0.0}}).elevation_rad;
        return sun_elevation < options.twilight_sun_elevation_rad;
    };
    for (double s = rise_s;; s = std::min(s + options.visibility_step_s, set_s)) {
        if (visible_at(s)) {
            if (!pass.visible_from) {
                pass.visible_from = e.time(s);
            }
            pass.visible_until = e.time(s);
            pass.visible = true;
        }
        if (s >= set_s) {
            break;
        }
    }
}

bool sunlit_at(const Evaluator& e, const PassOptions& options, double s) {
    const Sample x = e.sample(s);
    if (!x.ok) {
        return false;
    }
    const Vec3 sun_teme =
        sun_position_mod_km(ut1_julian_date(e.time(s), options.frame.eop.ut1_minus_utc_s));
    return is_sunlit(x.itrf.position_km, x.transform.to_ecef({sun_teme, {0, 0, 0}}).position_km);
}

} // namespace

LookAngles sun_look_angles(const Observer& observer, UtcTime t, const FrameOptions& frame) {
    const TemeEcefTransform transform(t, frame);
    const Vec3 sun_teme = sun_position_mod_km(ut1_julian_date(t, frame.eop.ut1_minus_utc_s));
    return look_angles(observer, {transform.to_ecef({sun_teme, {0, 0, 0}}).position_km, {0, 0, 0}});
}

PassSearch find_passes(const Sgp4Propagator& propagator, const Observer& observer, UtcTime start,
                       UtcTime end, const PassOptions& options) {
    const double window_s = std::chrono::duration<double>(end - start).count();
    if (!(window_s > 0.0) || window_s > kMaxWindowS) {
        throw InvalidArgumentError("pass window must be positive and at most 31 days");
    }
    if (!std::isfinite(options.min_elevation_rad) ||
        std::fabs(options.min_elevation_rad) > kPi / 2.0) {
        throw InvalidArgumentError("min elevation must be within [-90, 90] degrees");
    }
    if (!(options.visibility_step_s >= 1.0 && options.visibility_step_s <= 600.0)) {
        throw InvalidArgumentError("visibility step must be within [1, 600] s");
    }

    PassSearch result;
    const double period_s = propagator.mean_orbit().period_min * 60.0;
    const double h = std::clamp(period_s / 100.0, 10.0, 60.0);
    result.step_s = h;
    const Evaluator e(propagator, observer, start, options);

    // 1. Coarse grid, truncated at the first SGP4 failure.
    std::vector<double> t;
    std::vector<double> f;
    for (double s = 0.0;; s = std::min(s + h, window_s)) {
        const Sample x = e.sample(s);
        if (!x.ok) {
            result.status = x.status;
            result.stopped_at = e.time(s);
            break;
        }
        t.push_back(s);
        f.push_back(x.look.elevation_rad - options.min_elevation_rad);
        if (s >= window_s) {
            break;
        }
    }
    const std::size_t n = t.size();
    if (n == 0) {
        return result;
    }
    const double valid_end = t.back();
    const bool clipped_by_failure = result.status != Sgp4Status::ok;

    // 2-4. Refine local maxima, then bracket rise and set around each positive one.
    for (std::size_t i = 0; i < n; ++i) {
        const bool rises_into = i == 0 || f[i] >= f[i - 1];
        const bool falls_after = i + 1 == n || f[i] >= f[i + 1];
        if (!(rises_into && falls_after)) {
            continue;
        }
        const double a = i == 0 ? t[0] : t[i - 1];
        const double b = i + 1 == n ? t[n - 1] : t[i + 1];
        double tm = b > a ? golden_max(e, a, b) : t[i];
        // The refined maximum can't be lower than the best sample it started from.
        if (e.f(tm) < f[i]) {
            tm = t[i];
        }
        if (!(e.f(tm) > 0.0)) {
            continue;
        }

        // Rise: the last grid sample at or before tm with f ≤ 0.
        Pass pass;
        double rise_s = 0.0;
        {
            std::size_t k = static_cast<std::size_t>(std::floor(tm / h));
            k = std::min(k, n - 1);
            while (true) {
                if (t[k] <= tm && f[k] <= 0.0) {
                    const double right = (k + 1 < n && t[k + 1] < tm && f[k + 1] > 0.0) ? t[k + 1] : tm;
                    rise_s = bisect(e, t[k], right);
                    break;
                }
                if (k == 0) {
                    rise_s = 0.0;
                    pass.starts_before_window = true;
                    break;
                }
                --k;
            }
        }
        // Set: the first grid sample at or after tm with f ≤ 0.
        double set_s = valid_end;
        {
            std::size_t k = std::min(static_cast<std::size_t>(std::ceil(tm / h)), n - 1);
            while (true) {
                if (t[k] >= tm && f[k] <= 0.0) {
                    const double left = (k > 0 && t[k - 1] > tm && f[k - 1] > 0.0) ? t[k - 1] : tm;
                    set_s = bisect(e, t[k], left);
                    break;
                }
                if (k + 1 == n) {
                    set_s = valid_end;
                    pass.ends_after_window = true;
                    break;
                }
                ++k;
            }
        }
        if (clipped_by_failure && set_s >= valid_end) {
            pass.ends_after_window = true;
        }

        // Merge with the previous pass if it is the same interval (two maxima in one pass).
        if (!result.passes.empty()) {
            Pass& prev = result.passes.back();
            const double prev_rise =
                std::chrono::duration<double>(prev.rise.time - start).count();
            if (std::fabs(prev_rise - rise_s) <= 2.0 * kRootToleranceS) {
                if (e.f(tm) + options.min_elevation_rad > prev.culmination.elevation_rad) {
                    prev.culmination = e.point(tm);
                    prev.sunlit_at_culmination = sunlit_at(e, options, tm);
                }
                continue;
            }
        }

        pass.rise = e.point(rise_s);
        pass.culmination = e.point(tm);
        pass.set = e.point(set_s);
        pass.sunlit_at_culmination = sunlit_at(e, options, tm);
        assess_visibility(e, observer, options, rise_s, set_s, pass);
        result.passes.push_back(pass);
    }
    return result;
}

} // namespace astrovision
