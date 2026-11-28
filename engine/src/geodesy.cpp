#include <astrovision/constants.hpp>
#include <astrovision/error.hpp>
#include <astrovision/geodesy.hpp>

#include <cmath>

namespace astrovision {

namespace {

constexpr double kA = wgs84::kSemiMajorAxis;
constexpr double kF = wgs84::kFlattening;
constexpr double kB = wgs84::kSemiMinorAxis;
constexpr double kE2 = wgs84::kEccentricitySq;
constexpr double kEp2 = kE2 / (1.0 - kE2); // second eccentricity squared e'²

double prime_vertical_radius(double sin_lat) {
    return kA / std::sqrt(1.0 - kE2 * sin_lat * sin_lat);
}

double normalise_longitude(double lon) {
    lon = std::remainder(lon, kTwoPi); // in [−π, π]
    return lon <= -kPi ? lon + kTwoPi : lon;
}

} // namespace

Geodetic Geodetic::from_degrees(double latitude_deg, double longitude_deg, double height_km) {
    if (!std::isfinite(latitude_deg) || !std::isfinite(longitude_deg) ||
        !std::isfinite(height_km)) {
        throw InvalidArgumentError("geodetic coordinates must be finite");
    }
    if (std::fabs(latitude_deg) > 90.0) {
        throw InvalidArgumentError("latitude must be within [-90, 90] degrees");
    }
    return Geodetic{latitude_deg * kDegToRad, normalise_longitude(longitude_deg * kDegToRad),
                    height_km};
}

Vec3 geodetic_to_ecef(const Geodetic& g) {
    if (!std::isfinite(g.latitude_rad) || !std::isfinite(g.longitude_rad) ||
        !std::isfinite(g.height_km) || std::fabs(g.latitude_rad) > kPi / 2.0) {
        throw InvalidArgumentError("invalid geodetic coordinates");
    }
    const double sin_lat = std::sin(g.latitude_rad);
    const double cos_lat = std::cos(g.latitude_rad);
    const double n = prime_vertical_radius(sin_lat);
    return Vec3{(n + g.height_km) * cos_lat * std::cos(g.longitude_rad),
                (n + g.height_km) * cos_lat * std::sin(g.longitude_rad),
                (n * (1.0 - kE2) + g.height_km) * sin_lat};
}

Geodetic ecef_to_geodetic(const Vec3& r) {
    if (!std::isfinite(r.x) || !std::isfinite(r.y) || !std::isfinite(r.z)) {
        throw InvalidArgumentError("ITRF position must be finite");
    }
    if (norm(r) < 1.0) {
        throw InvalidArgumentError("geodetic coordinates are undefined near the Earth's centre");
    }

    const double p = std::hypot(r.x, r.y);
    const double longitude = p > 0.0 ? std::atan2(r.y, r.x) : 0.0;

    // Initial reduced latitude: exact for a point on the ellipsoid, close otherwise.
    double beta = std::atan2(r.z, (1.0 - kF) * p);
    double lat = 0.0;
    for (int iteration = 0; iteration < 10; ++iteration) {
        const double sb = std::sin(beta);
        const double cb = std::cos(beta);
        lat = std::atan2(r.z + kEp2 * kB * sb * sb * sb, p - kE2 * kA * cb * cb * cb);
        const double next_beta = std::atan2((1.0 - kF) * std::sin(lat), std::cos(lat));
        const bool converged = std::fabs(next_beta - beta) <= 1e-15;
        beta = next_beta;
        if (converged) {
            break;
        }
    }

    const double sin_lat = std::sin(lat);
    const double n = prime_vertical_radius(sin_lat);
    const double height = p * std::cos(lat) + (r.z + kE2 * n * sin_lat) * sin_lat - n;
    return Geodetic{lat, longitude, height};
}

double geocentric_latitude(const Vec3& r) { return std::atan2(r.z, std::hypot(r.x, r.y)); }

} // namespace astrovision
