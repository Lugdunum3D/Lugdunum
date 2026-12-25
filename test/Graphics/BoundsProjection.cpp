#include <gtest/gtest.h>
#include "BoundsProjection.hpp"
#include <lug/Math/Geometry/Transform.hpp>
#include <limits>

namespace {
using namespace lug::Math;
using Geometry::BoundingBoxf;
const bounds::Viewport viewport{{10, 20}, {800, 600}, 0, 1};
const auto projection = Geometry::perspective(Geometry::radians(90.f), viewport.getRatio(), 1.f, 10.f);

void checkPixel(const Vec2f& p) {
    EXPECT_GE(p.x(), 10.f);
    EXPECT_LE(p.x(), 810.f);
    EXPECT_GE(p.y(), 20.f);
    EXPECT_LE(p.y(), 620.f);
}

int project(const BoundingBoxf& box) {
    return bounds::projectBox(box, projection, viewport, [](const Vec2f& a, const Vec2f& b) {
        checkPixel(a);
        checkPixel(b);
    });
}

TEST(BoundsProjection, ProjectsCornersAndFlipsY) {
    EXPECT_EQ(project({{-1, -1, -3}, {1, 1, -2}}), 12);
    Vec2f a, b;
    ASSERT_TRUE(bounds::projectSegment(projection * Vec4f{-1, 1, -2, 1},
                                       projection * Vec4f{1, -1, -2, 1}, viewport, a, b));
    EXPECT_NEAR(a.x(), 260.f, 0.001f);
    EXPECT_NEAR(a.y(), 170.f, 0.001f);
    EXPECT_NEAR(b.x(), 560.f, 0.001f);
    EXPECT_NEAR(b.y(), 470.f, 0.001f);
}

TEST(BoundsProjection, RejectsInvisibleAndInvalidGeometry) {
    EXPECT_EQ(project({{-1, -1, 2}, {1, 1, 3}}), 0);
    EXPECT_EQ(project({{-1, -1, -12}, {1, 1, -11}}), 0);
    EXPECT_EQ(project({{10, 10, -3}, {11, 11, -2}}), 0);
    EXPECT_EQ(project({}), 0);
    Vec2f a, b;
    EXPECT_FALSE(bounds::projectSegment({0, 0, 0, 0}, {0, 1, 0, 1}, viewport, a, b));
    EXPECT_FALSE(bounds::projectSegment({0, 0, 0, 1}, {std::numeric_limits<float>::infinity(), 0, 0, 1}, viewport, a, b));
}

TEST(BoundsProjection, ClipsBothEndpointsAndHonorsViewportChanges) {
    Vec2f a, b;
    ASSERT_TRUE(bounds::projectSegment({-2, 0, 0, 1}, {2, 0, 0, 1}, viewport, a, b));
    EXPECT_EQ(a, (Vec2f{10, 320}));
    EXPECT_EQ(b, (Vec2f{810, 320}));
    const bounds::Viewport smaller{{0, 0}, {320, 180}, 0, 1};
    ASSERT_TRUE(bounds::projectSegment({0, 2, 1, 1}, {0, -2, 1, 1}, smaller, a, b));
    EXPECT_EQ(a, (Vec2f{160, 0}));
    EXPECT_EQ(b, (Vec2f{160, 180}));
}

TEST(BoundsProjection, ClipsAtNearAndFarPlanesBeforeDivision) {
    Vec2f a, b;
    ASSERT_TRUE(bounds::projectSegment({0, 0, -1, -1}, {1, 0, 1, 3}, viewport, a, b));
    EXPECT_NEAR(a.x(), 610.f, 0.001f);
    EXPECT_NEAR(b.x(), 410.f + 400.f / 3.f, 0.001f);
    ASSERT_TRUE(bounds::projectSegment({0, 0, 0, 1}, {1, 0, 2, 1}, viewport, a, b));
    EXPECT_EQ(b, (Vec2f{610, 320}));
}

TEST(BoundsProjection, HandlesCameraInsideAndNearPlaneCrossings) {
    EXPECT_EQ(project({{-.5f, -.5f, -3}, {.5f, .5f, 2}}), 8);
    for (int step = -200; step <= 200; ++step) {
        const float z = step * .01f;
        EXPECT_LE(project({{-.25f, -.25f, z - 1}, {.25f, .25f, z + 1}}), 12);
    }
}

TEST(BoundsProjection, DrawsFlatBoundsOnceAndSkipsCollapsedViewports) {
    const BoundingBoxf flat{{-1, -1, -3}, {1, 1, -3}};
    EXPECT_EQ(project(flat), 4);
    EXPECT_EQ(project({{1, 1, -3}, {1, 1, -3}}), 0);
    EXPECT_EQ(bounds::projectBox(flat, projection, {}, [](const Vec2f&, const Vec2f&) {}), 0);
}
} // namespace
