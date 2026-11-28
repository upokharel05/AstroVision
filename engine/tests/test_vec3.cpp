#include <astrovision/constants.hpp>
#include <astrovision/vec3.hpp>

#include <gtest/gtest.h>

using namespace astrovision;

namespace {
void expect_vec_near(const Vec3& a, const Vec3& b, double tol = 1e-15) {
    EXPECT_NEAR(a.x, b.x, tol);
    EXPECT_NEAR(a.y, b.y, tol);
    EXPECT_NEAR(a.z, b.z, tol);
}
} // namespace

TEST(Vec3, ArithmeticIsConstexpr) {
    constexpr Vec3 a{1, 2, 3};
    constexpr Vec3 b{4, 5, 6};
    static_assert(a + b == Vec3{5, 7, 9});
    static_assert(b - a == Vec3{3, 3, 3});
    static_assert(2.0 * a == Vec3{2, 4, 6});
    static_assert(dot(a, b) == 32.0);
    static_assert(cross(a, b) == Vec3{-3, 6, -3});
    SUCCEED();
}

TEST(Vec3, CrossProductIsRightHanded) {
    expect_vec_near(cross({1, 0, 0}, {0, 1, 0}), {0, 0, 1});
    expect_vec_near(cross({0, 1, 0}, {0, 0, 1}), {1, 0, 0});
}

TEST(Vec3, Norm) { EXPECT_DOUBLE_EQ(norm({3, 4, 12}), 13.0); }

// Passive rotation: rotating the *frame* by +90° about z makes the old +x axis appear at −y.
TEST(Rotation, Rot3IsPassive) {
    expect_vec_near(rot3(kPi / 2) * Vec3{1, 0, 0}, {0, -1, 0});
    expect_vec_near(rot3(kPi / 2) * Vec3{0, 1, 0}, {1, 0, 0});
}

TEST(Rotation, Rot1AndRot2ArePassive) {
    expect_vec_near(rot1(kPi / 2) * Vec3{0, 1, 0}, {0, 0, -1});
    expect_vec_near(rot2(kPi / 2) * Vec3{0, 0, 1}, {-1, 0, 0});
}

TEST(Rotation, TransposeIsInverseAndNormIsPreserved) {
    const Mat3 r = rot3(0.7) * rot1(-0.3) * rot2(1.9);
    const Vec3 v{7000.0, -1200.5, 345.25};
    expect_vec_near(r.transposed() * (r * v), v, 1e-9);
    EXPECT_NEAR(norm(r * v), norm(v), 1e-9);
    const Mat3 should_be_identity = r * r.transposed();
    for (std::size_t i = 0; i < 3; ++i) {
        expect_vec_near(should_be_identity.rows[i], Mat3::identity().rows[i], 1e-15);
    }
}
