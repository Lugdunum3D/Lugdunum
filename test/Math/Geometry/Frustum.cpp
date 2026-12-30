#include <gtest/gtest.h>
#include <lug/Math/Geometry/Frustum.hpp>
#include <lug/Math/Geometry/Transform.hpp>
#include <random>

namespace lug {
namespace Math {
namespace Geometry {

TEST(Frustum, TestsAllSixClipPlanesAndIncludesContact) {
    const auto frustum = Frustumf::fromViewProjection(Mat4x4f::identity());
    ASSERT_TRUE(frustum.isValid());
    const Vec3f center{0, 0, 0.5f};
    EXPECT_TRUE(frustum.intersects({center, center}));

    for (uint8_t axis = 0; axis < 3; ++axis) {
        for (float side : {-1.f, 1.f}) {
            Vec3f contact = center;
            contact(axis) = (axis == 2 && side < 0) ? 0.f : side;
            Vec3f outside = contact;
            outside(axis) += side * 0.25f;
            BoundingBoxf box{outside, outside};
            EXPECT_FALSE(frustum.intersects(box));
            box.expand(contact);
            EXPECT_TRUE(frustum.intersects(box));
        }
    }
}

TEST(Frustum, SphereContactOnAllSixPlanes) {
    const auto frustum = Frustumf::fromViewProjection(Mat4x4f::identity());
    EXPECT_TRUE(frustum.intersectsSphere({0, 0, 0.5f}, 0.1f));
    for (uint8_t axis = 0; axis < 3; ++axis) {
        for (float side : {-1.f, 1.f}) {
            Vec3f center{0, 0, 0.5f};
            center(axis) = ((axis == 2 && side < 0) ? 0.f : side) + side * 0.25f;
            EXPECT_TRUE(frustum.intersectsSphere(center, 0.25f));
            EXPECT_TRUE(frustum.intersectsSphere(center, 0.3f));
            EXPECT_FALSE(frustum.intersectsSphere(center, 0.249f));
        }
    }
}

TEST(Frustum, SphereUsesWorldDistancesForUnnormalizedPlanes) {
    const auto frustum = Frustumf::fromViewProjection(perspective(radians(65.f), 1.6f, 0.05f, 100.f));
    // The top plane is 4.06 units away. (0, 3, -5) is visible and within range.
    EXPECT_TRUE(frustum.intersectsSphere({0, 8, -5}, 6.f));
    EXPECT_FALSE(frustum.intersectsSphere({0, 8, -5}, 4.f));
    EXPECT_TRUE(frustum.intersectsSphere({0, 0, -101}, 1.f));
    EXPECT_FALSE(frustum.intersectsSphere({0, 0, -102}, 1.f));
    const auto wide = Frustumf::fromViewProjection(perspective(radians(90.f), 2.f, 1.f, 10.f));
    EXPECT_TRUE(wide.intersectsSphere({0, 0, 1}, 2.f));
    EXPECT_FALSE(wide.intersectsSphere({0, 0, 1}, 1.9f));

    const auto orthoView = Frustumd::fromViewProjection(ortho(-2., 4., -1., 3., 1., 9.));
    EXPECT_TRUE(orthoView.intersectsSphere({5, 0, -2}, 1.));
    EXPECT_FALSE(orthoView.intersectsSphere({5, 0, -2}, 0.99));
    EXPECT_TRUE(Frustumf{}.intersectsSphere({40, 0, 0}, 1.f));
    EXPECT_TRUE(frustum.intersectsSphere({40, 0, 0}, std::numeric_limits<float>::quiet_NaN()));
}

TEST(Frustum, PerspectiveRejectsBehindCameraAndOutsideDepthRange) {
    const auto frustum = Frustumf::fromViewProjection(perspective(radians(90.f), 2.f, 1.f, 10.f));
    ASSERT_TRUE(frustum.isValid());
    EXPECT_TRUE(frustum.intersects({{3, 0, -2}, {3.5f, 1, -2}}));
    EXPECT_FALSE(frustum.intersects({{5, 0, -2}, {6, 1, -2}}));
    EXPECT_FALSE(frustum.intersects({{-1, -1, 1}, {1, 1, 2}}));
    EXPECT_FALSE(frustum.intersects({{-1, -1, -0.75f}, {1, 1, -0.5f}}));
    EXPECT_FALSE(frustum.intersects({{-1, -1, -12}, {1, 1, -11}}));
    EXPECT_TRUE(frustum.intersects({{-1, -1, -1.5f}, {1, 1, -0.5f}}));
    EXPECT_TRUE(frustum.intersects({{-1, -1, -11}, {1, 1, -9}}));
}

TEST(Frustum, KeepsIntersectionsEvenWhenAllCornersAreOutside) {
    const auto frustum = Frustumf::fromViewProjection(perspective(radians(60.f), 1.f, 1.f, 10.f));
    EXPECT_TRUE(frustum.intersects({{-20, -20, -20}, {20, 20, 20}}));
    EXPECT_TRUE(frustum.intersects({{-20, -1, -3}, {20, 1, -3}}));
}

TEST(Frustum, PreservesPerspectiveDepthContactsAtLargeFarNearRatios) {
    const auto check = [](float nearPlane, float farPlane) {
        const auto projection = perspective(radians(60.f), 16.f / 9.f, nearPlane, farPlane);
        const auto frustum = Frustumf::fromViewProjection(projection);
        EXPECT_TRUE(frustum.intersects({{0, 0, -nearPlane}, {0, 0, 0}}));
        EXPECT_TRUE(frustum.intersects({{0, 0, -farPlane - 1}, {0, 0, -farPlane}}));
        EXPECT_FALSE(frustum.intersects({{0, 0, -farPlane - 2}, {0, 0, -farPlane - 1}}));
    };
    check(0.05f, 100.f);
    check(0.1f, 250.f);
}

TEST(Frustum, OrthographicUsesAsymmetricExtentsAndViewTransform) {
    const auto view = lookAt(Vec3d{5, 3, 2}, Vec3d{6, 3, 2}, Vec3d{0, 1, 0});
    const auto projection = ortho(-2., 4., -1., 3., 1., 9.);
    const auto frustum = Frustumd::fromViewProjection(projection * view);
    ASSERT_TRUE(frustum.isValid());
    // Looking along world +X, with +Z to the right and +Y up.
    EXPECT_TRUE(frustum.intersects({{6, 2, 0}, {14, 6, 6}}));
    EXPECT_TRUE(frustum.intersects({{14, 6, 6}, {15, 7, 7}}));
    EXPECT_FALSE(frustum.intersects({{5, 3, 1}, {5.9, 4, 2}}));
    EXPECT_FALSE(frustum.intersects({{15, 3, 1}, {16, 4, 2}}));
    EXPECT_FALSE(frustum.intersects({{7, 3, -2}, {8, 4, -1}}));
    EXPECT_FALSE(frustum.intersects({{7, 7, 1}, {8, 8, 2}}));
}

TEST(Frustum, InvalidInputDisablesRejection) {
    const BoundingBoxf outside{{10, 10, 10}, {11, 11, 11}};
    EXPECT_TRUE(Frustumf::fromViewProjection(Mat4x4f::identity()).intersects({}));
    EXPECT_TRUE(Frustumf{}.intersects(outside));
    auto matrix = Mat4x4f(0);
    EXPECT_FALSE(Frustumf::fromViewProjection(matrix).isValid());
    matrix = Mat4x4f::identity();
    matrix(2, 3) = std::numeric_limits<float>::quiet_NaN();
    const auto frustum = Frustumf::fromViewProjection(matrix);
    EXPECT_FALSE(frustum.isValid());
    EXPECT_TRUE(frustum.intersects(outside));
}

TEST(Frustum, CoincidentRowsDisableCullingEvenWithNonzeroPlaneNormals) {
    auto matrix = Mat4x4f::identity();
    matrix(0, 0) = 0;
    matrix(0, 1) = 1;
    const auto frustum = Frustumf::fromViewProjection(matrix);
    EXPECT_FALSE(frustum.isValid());
    EXPECT_TRUE(frustum.intersects({{10, 10, 10}, {11, 11, 11}}));
}

// Independent reference: transform all corners, then check whether any clip
// inequality fails for every corner. Never divide by w behind the camera.
template <typename T>
static bool intersectsClipSpace(const Matrix<4, 4, T>& viewProjection, const BoundingBox<T>& box) {
    const auto& lo = box.getMin();
    const auto& hi = box.getMax();
    bool inside[6]{};
    for (int corner = 0; corner < 8; ++corner) {
        const auto p = viewProjection * Vector<4, T>{
            (corner & 1) ? hi.x() : lo.x(), (corner & 2) ? hi.y() : lo.y(),
            (corner & 4) ? hi.z() : lo.z(), T(1)
        };
        inside[0] |= p.x() >= -p.w();
        inside[1] |= p.x() <= p.w();
        inside[2] |= p.y() >= -p.w();
        inside[3] |= p.y() <= p.w();
        inside[4] |= p.z() >= 0;
        inside[5] |= p.z() <= p.w();
    }
    return inside[0] && inside[1] && inside[2] && inside[3] && inside[4] && inside[5];
}

template <typename T>
static void checkAgainstCorners() {
    const auto view = lookAt(Vector<3, T>{6, -2, 9}, Vector<3, T>{1, 2, 0}, Vector<3, T>{0, 1, 0});
    const auto perspectiveView = perspective(radians(T(65)), T(1.6), T(1), T(24)) * view;
    const auto orthoView = ortho(T(-6), T(4), T(-3), T(7), T(1), T(24)) * view;
    std::mt19937 random(42);
    std::uniform_real_distribution<T> coordinate(T(-20), T(20));
    std::uniform_real_distribution<T> size(T(0), T(5));
    for (const auto& matrix : {perspectiveView, orthoView}) {
        const auto frustum = Frustum<T>::fromViewProjection(matrix);
        for (int iteration = 0; iteration < 1000; ++iteration) {
            SCOPED_TRACE(iteration);
            const Vector<3, T> lo{coordinate(random), coordinate(random), coordinate(random)};
            const BoundingBox<T> box{lo, lo + Vector<3, T>{size(random), size(random), size(random)}};
            ASSERT_EQ(intersectsClipSpace(matrix, box), frustum.intersects(box));
        }
    }
}

TEST(Frustum, MatchesEightCornersInClipSpace) {
    checkAgainstCorners<float>();
    checkAgainstCorners<double>();
}

} // Geometry
} // Math
} // lug
