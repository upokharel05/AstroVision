#pragma once
/// @file vec3.hpp
/// Minimal 3-vector and 3x3 matrix types (see docs/adr/0003 for why Eigen is deferred).
///
/// Rotation convention: the `rot1/rot2/rot3` functions are *passive* (frame) rotations, as in
/// Vallado. rot3(θ) re-expresses a fixed vector in a frame rotated by +θ about z:
///
///     rot3(θ) = [  cos θ   sin θ   0 ]
///               [ -sin θ   cos θ   0 ]
///               [    0       0     1 ]

#include <array>
#include <cmath>

namespace astrovision {

struct Vec3 {
    double x{0.0};
    double y{0.0};
    double z{0.0};

    constexpr Vec3& operator+=(const Vec3& o) {
        x += o.x;
        y += o.y;
        z += o.z;
        return *this;
    }
    constexpr Vec3& operator-=(const Vec3& o) {
        x -= o.x;
        y -= o.y;
        z -= o.z;
        return *this;
    }
    constexpr Vec3& operator*=(double s) {
        x *= s;
        y *= s;
        z *= s;
        return *this;
    }
    friend constexpr bool operator==(const Vec3&, const Vec3&) = default;
};

constexpr Vec3 operator+(Vec3 a, const Vec3& b) { return a += b; }
constexpr Vec3 operator-(Vec3 a, const Vec3& b) { return a -= b; }
constexpr Vec3 operator-(const Vec3& a) { return {-a.x, -a.y, -a.z}; }
constexpr Vec3 operator*(Vec3 a, double s) { return a *= s; }
constexpr Vec3 operator*(double s, Vec3 a) { return a *= s; }
constexpr Vec3 operator/(const Vec3& a, double s) { return {a.x / s, a.y / s, a.z / s}; }

constexpr double dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline double norm(const Vec3& a) { return std::sqrt(dot(a, a)); }

/// Row-major 3x3 matrix.
struct Mat3 {
    std::array<Vec3, 3> rows{};

    static constexpr Mat3 identity() { return {{Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}}}; }

    [[nodiscard]] constexpr Mat3 transposed() const {
        const auto& r = rows;
        return {{Vec3{r[0].x, r[1].x, r[2].x}, Vec3{r[0].y, r[1].y, r[2].y},
                 Vec3{r[0].z, r[1].z, r[2].z}}};
    }
    friend constexpr bool operator==(const Mat3&, const Mat3&) = default;
};

constexpr Vec3 operator*(const Mat3& m, const Vec3& v) {
    return {dot(m.rows[0], v), dot(m.rows[1], v), dot(m.rows[2], v)};
}

constexpr Mat3 operator*(const Mat3& a, const Mat3& b) {
    const Mat3 bt = b.transposed();
    Mat3 out;
    for (std::size_t i = 0; i < 3; ++i) {
        out.rows[i] = {dot(a.rows[i], bt.rows[0]), dot(a.rows[i], bt.rows[1]),
                       dot(a.rows[i], bt.rows[2])};
    }
    return out;
}

/// Passive rotation about the x axis by `angle` [rad].
inline Mat3 rot1(double angle) {
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    return {{Vec3{1, 0, 0}, Vec3{0, c, s}, Vec3{0, -s, c}}};
}

/// Passive rotation about the y axis by `angle` [rad].
inline Mat3 rot2(double angle) {
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    return {{Vec3{c, 0, -s}, Vec3{0, 1, 0}, Vec3{s, 0, c}}};
}

/// Passive rotation about the z axis by `angle` [rad].
inline Mat3 rot3(double angle) {
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    return {{Vec3{c, s, 0}, Vec3{-s, c, 0}, Vec3{0, 0, 1}}};
}

} // namespace astrovision
