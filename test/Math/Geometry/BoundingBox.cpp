#include <gtest/gtest.h>
#include <lug/Math/Geometry/BoundingBox.hpp>
#include <lug/Math/Geometry/Transform.hpp>
#include <random>

namespace lug {
namespace Math {
namespace Geometry {

TEST(BoundingBox, EmptyAndInvalidBounds) {
    BoundingBoxf empty;
    EXPECT_FALSE(empty.isValid());
    EXPECT_FALSE(empty.contains({0, 0, 0}));
    EXPECT_FALSE(empty.intersects(empty));
    EXPECT_FALSE(empty.transformed(Mat4x4f::identity()).isValid());
    EXPECT_EQ(empty.getCenter(), Vec3f(0));
    EXPECT_EQ(empty.getSize(), Vec3f(0));
    EXPECT_EQ(empty.getHalfExtent(), Vec3f(0));

    BoundingBoxf inverted{{0, 5, 0}, {1, 4, 1}};
    EXPECT_FALSE(inverted.isValid());
    inverted.expand({2, 3, 4});
    EXPECT_EQ(inverted.getMin(), inverted.getMax());
    empty.expand({0, std::numeric_limits<float>::infinity(), 2});
    EXPECT_FALSE(empty.isValid());
    EXPECT_FALSE(BoundingBoxf(Vec3f(0), Vec3f(std::numeric_limits<float>::quiet_NaN())).isValid());
}

TEST(BoundingBox, ExpandsFromFirstPointAndSupportsFlatGeometry) {
    BoundingBoxf box;
    box.expand({2, 5, 3});
    EXPECT_TRUE(box.isValid());
    EXPECT_EQ(box.getMin(), (Vec3f{2, 5, 3}));
    EXPECT_EQ(box.getMax(), box.getMin());
    box.expand({6, 1, 3});
    EXPECT_TRUE(box.isValid());
    EXPECT_EQ(box.getMin(), (Vec3f{2, 1, 3}));
    EXPECT_EQ(box.getMax(), (Vec3f{6, 5, 3}));
    EXPECT_EQ(box.getCenter(), (Vec3f{4, 3, 3}));
    EXPECT_EQ(box.getSize(), (Vec3f{4, 4, 0}));
    EXPECT_EQ(box.getHalfExtent(), (Vec3f{2, 2, 0}));
    EXPECT_FALSE(box.contains({0, 0, 0}));
    EXPECT_TRUE(box.contains({4, 3, 3}));
    EXPECT_FALSE(box.contains({4, 3, 2}));
}

TEST(BoundingBox, MergesNegativeBoundsAndEmptyBoxes) {
    BoundingBoxf box;
    box.expand({-7, -3, -9});
    box.expand({-3, -5, -6});
    EXPECT_EQ(box.getMax(), (Vec3f{-3, -3, -6}));
    BoundingBoxf result;
    result.merge(box);
    result.merge({{-8, -4, -7}, {-5, -2, -1}});
    result.merge({});
    EXPECT_EQ(result.getMin(), (Vec3f{-8, -5, -9}));
    EXPECT_EQ(result.getMax(), (Vec3f{-3, -2, -1}));
}

TEST(BoundingBox, IncludesBoundaryContacts) {
    const BoundingBoxf box{{-1, -1, -1}, {1, 1, 1}};
    const BoundingBoxf touching{{1, 1, 1}, {2, 2, 2}};
    EXPECT_TRUE(box.contains(box.getMin()));
    EXPECT_TRUE(box.contains(box.getMax()));
    EXPECT_TRUE(box.intersects(touching));
    EXPECT_TRUE(touching.intersects(box));
    EXPECT_TRUE(box.intersects({{0, 0, 0}, {2, 2, 2}}));
    EXPECT_FALSE(box.intersects({{-2, 2, 0}, {0, 3, 1}}));
    EXPECT_FALSE(box.intersects({}));
}

TEST(BoundingBox, IdentityPreservesFractionalBounds) {
    const BoundingBoxf box{{0.1f, 0.01f, -3}, {0.7f, 100, -1}};
    const auto result = box.transformed(Mat4x4f::identity());
    EXPECT_EQ(box.getMin(), result.getMin());
    EXPECT_EQ(box.getMax(), result.getMax());
}

TEST(BoundingBox, TranslatesScalesAndReflects) {
    const BoundingBoxf box{{1, -2, 3}, {4, 1, 6}};
    const auto transform = translate(Vec3f{10, 5, -3}) * scale(Vec3f{-2, 3, 0});
    const auto result = box.transformed(transform);
    EXPECT_EQ(result.getMin(), (Vec3f{2, -1, -3}));
    EXPECT_EQ(result.getMax(), (Vec3f{8, 8, -3}));
}

TEST(BoundingBox, RotatesAroundAnAxis) {
    const BoundingBoxd box{{-1, -1, 2}, {1, 1, 4}};
    const auto result = box.transformed(rotate(radians(45.0), Vec3d{0, 0, 1}));
    EXPECT_NEAR(result.getMin().x(), -std::sqrt(2.0), 1e-12);
    EXPECT_NEAR(result.getMax().y(), std::sqrt(2.0), 1e-12);
    EXPECT_DOUBLE_EQ(result.getMin().z(), 2.0);
    EXPECT_DOUBLE_EQ(result.getMax().z(), 4.0);
}

template <typename T>
static void checkAffineTransforms() {
    std::mt19937 random(42);
    std::uniform_real_distribution<T> value(T(-5), T(5));
    for (int iteration = 0; iteration < 1000; ++iteration) {
        SCOPED_TRACE(iteration);
        BoundingBox<T> box;
        box.expand({value(random), value(random), value(random)});
        box.expand({value(random), value(random), value(random)});

        auto transform = Matrix<4, 4, T>::identity();
        for (uint8_t row = 0; row < 3; ++row) {
            for (uint8_t col = 0; col < 4; ++col) {
                transform(row, col) = value(random);
            }
        }

        const auto result = box.transformed(transform);
        BoundingBox<T> reference;
        for (int corner = 0; corner < 8; ++corner) {
            const Vector<3, T> point{
                (corner & 1) ? box.getMax().x() : box.getMin().x(),
                (corner & 2) ? box.getMax().y() : box.getMin().y(),
                (corner & 4) ? box.getMax().z() : box.getMin().z()
            };
            const auto cornerPosition = transform * point;
            ASSERT_TRUE(result.contains(cornerPosition));
            reference.expand(cornerPosition);
        }

        const T tolerance = T(256) * std::numeric_limits<T>::epsilon();
        for (uint8_t i = 0; i < 3; ++i) {
            ASSERT_NEAR(result.getMin()(i), reference.getMin()(i), tolerance);
            ASSERT_NEAR(result.getMax()(i), reference.getMax()(i), tolerance);
        }
    }
}

TEST(BoundingBox, MatchesEightTransformedCorners) {
    checkAffineTransforms<float>();
    checkAffineTransforms<double>();
}

} // Geometry
} // Math
} // lug
