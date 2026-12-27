#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <lug/Graphics/Builder/Camera.hpp>
#include <lug/Graphics/Builder/Light.hpp>
#include <lug/Graphics/Render/RenderScene.hpp>
#include <lug/Graphics/Render/ShadowCascade.hpp>
#include <lug/Graphics/Render/View.hpp>
#include <lug/Math/Geometry/Transform.hpp>
#include "SceneTest.hpp"

namespace lug {
namespace Graphics {
namespace {

using Math::Mat4x4f;
using Math::Vec3f;
using Math::Vec4f;
using Render::ShadowCascade;
namespace Geometry = Math::Geometry;

TEST(ShadowProjection, CoversPerspectiveCornersForVerticalHorizontalAndObliqueSun) {
    const auto fov = Geometry::radians(65.f);
    const float aspect = 16.f / 9.f;
    const auto projection = Geometry::perspective(fov, aspect, 0.05f, 100.f);
    const auto world = Geometry::translate<float>({8.5f, 1.55f, -0.3f}) *
                       Geometry::rotate<float>(Geometry::radians(73.f), {0, 1, 0});
    for (const Vec3f& direction : {Vec3f{0, -1, 0}, Vec3f{0, 1, 0}, Vec3f{0.00001f, -1, 0},
                                    Vec3f{1, 0, 0}, Vec3f{-0.45f, -1.f, 0.55f}}) {
        const auto cascade = ShadowCascade::fit(world, projection, 0.05f, 30.f, direction);
        ASSERT_TRUE(cascade.isValid());
        const auto matrix = cascade.projection * cascade.view;
        for (float distance : {0.05f, 30.f}) {
            // Derive the corners directly from the FOV, independently of the inverse projection.
            const float h = distance * std::tan(fov * 0.5f);
            for (float x : {-aspect * h, aspect * h}) {
                for (float y : {-h, h}) {
                    const auto point = world * Vec3f{x, y, -distance};
                    const auto clip = matrix * Vec4f{point, 1.f};
                    EXPECT_FLOAT_EQ(clip.w(), 1.f);
                    EXPECT_LE(std::abs(clip.x()), 1.f);
                    EXPECT_LE(std::abs(clip.y()), 1.f);
                    EXPECT_GE(clip.z(), 0.f);
                    EXPECT_LE(clip.z(), 1.f);
                    EXPECT_TRUE(cascade.frustum.intersects({point, point}));
                }
            }
        }
        // Depth must increase along the light rays, independent of direction length.
        const auto ray = matrix * Vec4f{direction, 0.f};
        EXPECT_NEAR(ray.x(), 0.f, 1e-6f);
        EXPECT_NEAR(ray.y(), 0.f, 1e-6f);
        EXPECT_GT(ray.z(), 0.f);
    }
}

TEST(ShadowProjection, FitsOnlyTheRequestedSliceInLinearCameraDepth) {
    const auto projection = Geometry::perspective(Geometry::radians(90.f), 2.f, 0.05f, 100.f);
    const auto cascade = ShadowCascade::fit(Mat4x4f::identity(), projection, 3.f, 10.f, {0, 0, -2});
    ASSERT_TRUE(cascade.isValid());
    const auto matrix = cascade.projection * cascade.view;
    EXPECT_NEAR((matrix * Vec4f{0, 0, -3, 1}).z(), 0.f, 1e-5f);
    EXPECT_NEAR((matrix * Vec4f{20, 10, -10, 1}).z(), 1.f, 1e-5f);
    EXPECT_NEAR((matrix * Vec4f{20, 10, -10, 1}).x(), 1.f, 1e-5f);
    EXPECT_FALSE(cascade.frustum.intersects({{-1, -1, -2}, {1, 1, -1}}));
    EXPECT_FALSE(cascade.frustum.intersects({{-1, -1, -11}, {1, 1, -10.1f}}));
    EXPECT_FALSE(cascade.frustum.intersects({{20.1f, 0, -10}, {21, 1, -9}}));
}

TEST(ShadowProjection, HandlesOffCenterOrthographicCameras) {
    const auto projection = Geometry::ortho(-2.f, 4.f, -1.f, 3.f, 1.f, 100.f);
    const auto world = Geometry::translate<float>({10, -2, 4});
    const auto cascade = ShadowCascade::fit(world, projection, 1.f, 8.f, {0, 0, -1});
    ASSERT_TRUE(cascade.isValid());
    const auto matrix = cascade.projection * cascade.view;
    const auto lo = matrix * Vec4f{8, -3, 3, 1};
    const auto hi = matrix * Vec4f{14, 1, -4, 1};
    EXPECT_NEAR(lo.x(), -1.f, 3e-5f);
    EXPECT_NEAR(lo.y(), -1.f, 3e-5f);
    EXPECT_NEAR(lo.z(), 0.f, 1e-5f);
    EXPECT_NEAR(hi.x(), 1.f, 3e-5f);
    EXPECT_NEAR(hi.y(), 1.f, 3e-5f);
    EXPECT_NEAR(hi.z(), 1.f, 1e-5f);
}

TEST(ShadowProjection, StableScaleCoversAllCornersThroughAFullRotation) {
    const float fov = Geometry::radians(65.f);
    const float aspect = 16.f / 9.f;
    const auto projection = Geometry::perspective(fov, aspect, 0.05f, 100.f);
    for (const Vec3f& sun : {Vec3f{0, -1, 0}, Vec3f{1, 0, 0}, Vec3f{-0.45f, -1.f, 0.55f}}) {
        const auto initial = ShadowCascade::fit(Mat4x4f::identity(), projection, 0.05f, 30.f, sun, 1024);
        ASSERT_TRUE(initial.isValid());
        EXPECT_TRUE(initial.stabilized);
        const float scale = initial.projection(0, 0);
        for (int angle = 0; angle <= 360; ++angle) {
            const auto world = Geometry::translate<float>({-8.5f, 1.55f, -0.3f}) *
                               Geometry::rotate<float>(Geometry::radians(static_cast<float>(angle)), {0, 1, 0});
            const auto cascade = ShadowCascade::fit(world, projection, 0.05f, 30.f, sun, 1024);
            ASSERT_TRUE(cascade.isValid());
            EXPECT_FLOAT_EQ(cascade.projection(0, 0), scale);
            EXPECT_FLOAT_EQ(cascade.projection(1, 1), scale);
            const auto vp = cascade.projection * cascade.view;
            for (float distance : {0.05f, 30.f}) {
                const float h = distance * std::tan(fov * 0.5f);
                for (float x : {-aspect * h, aspect * h}) {
                    for (float y : {-h, h}) {
                        const auto point = world * Vec3f{x, y, -distance};
                        EXPECT_TRUE(cascade.receiverBounds.contains(cascade.view * point));
                        const auto clip = vp * Vec4f{point, 1.f};
                        // A two-texel footprint must fit even during rotation.
                        EXPECT_LE(std::abs(clip.x()), 1.f - 4.f / 1024.f);
                        EXPECT_LE(std::abs(clip.y()), 1.f - 4.f / 1024.f);
                        EXPECT_GE(clip.z(), -1e-5f);
                        EXPECT_LE(clip.z(), 1.f + 1e-5f);
                    }
                }
            }
        }
        const auto wider = Geometry::perspective(Geometry::radians(80.f), aspect, 0.05f, 100.f);
        EXPECT_LT(ShadowCascade::fit(Mat4x4f::identity(), wider, 0.05f, 30.f, sun, 1024).projection(0, 0), scale);
    }
}

TEST(ShadowProjection, SnapsBothAxesAtHalfTexelForPositiveAndNegativePositions) {
    const auto projection = Geometry::ortho(-2.f, 4.f, -1.f, 3.f, 1.f, 100.f);
    const Vec3f sun{0, 0, -1};
    for (uint32_t resolution : {6u, 511u, 1024u, 2048u}) {
        const auto at = [&](float offset) {
            const auto camera = Geometry::translate<float>({-1.f + offset, -1.f - offset, 0.f});
            return ShadowCascade::fit(camera, projection, 1.f, 8.f, sun, resolution);
        };
        const auto initial = at(0.f);
        ASSERT_TRUE(initial.isValid());
        const float pitch = 2.f / (initial.projection(0, 0) * resolution);
        // Off-center ortho slice has half-extents (3, 2, 3.5).
        EXPECT_NEAR(pitch * (resolution - 5), 2.f * std::sqrt(25.25f), 1e-4f);
        for (float sign : {-1.f, 1.f}) {
            const auto small = at(sign * 0.49f * pitch);
            ASSERT_TRUE(small.isValid());
            // Only XY is snapped. The depth margin still follows the receiver bounds.
            const auto before = initial.projection * initial.view;
            const auto after = small.projection * small.view;
            for (uint8_t col = 0; col < 4; ++col) {
                EXPECT_FLOAT_EQ(before(0, col), after(0, col));
                EXPECT_FLOAT_EQ(before(1, col), after(1, col));
            }
            const auto moved = at(sign * 0.51f * pitch);
            ASSERT_TRUE(moved.isValid());
            const auto matrix = moved.projection * moved.view;
            EXPECT_NEAR(matrix(0, 3) * resolution * 0.5f, -sign, 1e-4f);
            EXPECT_NEAR(matrix(1, 3) * resolution * 0.5f, sign, 1e-4f);
        }
    }
    EXPECT_FALSE(ShadowCascade::fit(Mat4x4f::identity(), projection, 1.f, 8.f, sun, 1).isValid());
}

TEST(ShadowProjection, ReservesSpaceForSnappingAtTheEdgeOfTheSlice) {
    const auto projection = Geometry::ortho(-4.f, 4.f, -0.01f, 0.01f, 1.f, 100.f);
    const auto initial = ShadowCascade::fit(Mat4x4f::identity(), projection, 1.f, 1.02f, {0, 0, -1}, 64);
    ASSERT_TRUE(initial.isValid());
    const float pitch = initial.projectionBounds.getSize().x() / 64.f;
    for (float phase : {-0.501f, -0.5f, -0.499f, 0.499f, 0.5f, 0.501f}) {
        const auto world = Geometry::translate<float>({phase * pitch, 0.f, 0.f});
        const auto cascade = ShadowCascade::fit(world, projection, 1.f, 1.02f, {0, 0, -1}, 64);
        ASSERT_TRUE(cascade.isValid());
        const auto vp = cascade.projection * cascade.view * world;
        for (float x : {-4.f, 4.f}) {
            const float edge = (vp * Vec4f{x, 0, -1, 1}).x();
            EXPECT_GE((1.f - std::abs(edge)) * 32.f, 2.f - 1e-5f);
        }
    }
}

TEST(ShadowProjection, KeepsScaledOffCenterSliceInsideAtLargeCoordinates) {
    const auto projection = Geometry::ortho(-2.f, 4.f, -1.f, 3.f, 1.f, 100.f);
    const auto world = Geometry::translate<float>({-12345.f, 5678.f, -1024.f}) *
                       Geometry::scale<float>({3.f, 1.f, 0.5f});
    const auto cascade = ShadowCascade::fit(world, projection, 1.f, 8.f, {1, -2, 3}, 1024);
    ASSERT_TRUE(cascade.isValid());
    const auto vp = cascade.projection * cascade.view;
    for (float x : {-2.f, 4.f}) {
        for (float y : {-1.f, 3.f}) {
            for (float z : {-1.f, -8.f}) {
                const auto clip = vp * Vec4f{world * Vec3f{x, y, z}, 1.f};
                EXPECT_LE(std::abs(clip.x()), 1.f);
                EXPECT_LE(std::abs(clip.y()), 1.f);
                EXPECT_GE(clip.z(), 0.f);
                EXPECT_LE(clip.z(), 1.f);
            }
        }
    }
}

TEST(ShadowProjection, TightFitUsesTheSameBoundsForProjectionAndSelection) {
    const auto world = Geometry::translate<float>({7.f, 3.f, -5.f});
    const auto projection = Geometry::ortho(-2.f, 4.f, -1.f, 3.f, 1.f, 100.f);
    const auto cascade = ShadowCascade::fit(world, projection, 1.f, 8.f, {0, 0, -1});
    ASSERT_TRUE(cascade.isValid());
    EXPECT_EQ(cascade.projectionBounds.getMin(), cascade.receiverBounds.getMin());
    EXPECT_EQ(cascade.projectionBounds.getMax(), cascade.receiverBounds.getMax());
}

TEST(ShadowProjection, ReceiverGuardFollowsTheSliceInsideTheSnappedMap) {
    const auto projection = Geometry::ortho(-2.f, 4.f, -1.f, 3.f, 1.f, 100.f);
    const Vec3f sun{0, 0, -1};
    for (uint32_t resolution : {8u, 511u, 1024u}) {
        const auto initial = ShadowCascade::fit(Mat4x4f::identity(), projection, 1.f, 8.f, sun, resolution);
        ASSERT_TRUE(initial.isValid());
        const float texel = initial.projectionBounds.getSize().x() / resolution;
        for (float offset : {-11.25f, -0.51f, -0.49f, 0.49f, 0.51f, 13.25f}) {
            const auto eye = Vec3f{offset * texel - 1.f, -offset * texel - 1.f, 2.f};
            const auto world = Geometry::translate(eye);
            const auto cascade = ShadowCascade::fit(world, projection, 1.f, 8.f, sun, resolution);
            ASSERT_TRUE(cascade.isValid());
            const auto& map = cascade.projectionBounds;
            const auto& query = cascade.receiverBounds;
            EXPECT_TRUE(map.contains(query.getMin()));
            EXPECT_TRUE(map.contains(query.getMax()));
            const auto lo = cascade.view * (world * Vec3f{-2, -1, -8});
            const auto hi = cascade.view * (world * Vec3f{4, 3, -1});
            EXPECT_TRUE(query.contains(lo));
            EXPECT_TRUE(query.contains(hi));
            // Compare against the unpadded slice to isolate the filter from the
            // floating-point safety margin, which grows with world coordinates.
            const auto slice = ShadowCascade::fit(world, projection, 1.f, 8.f, sun);
            ASSERT_TRUE(slice.isValid());
            for (uint8_t axis = 0; axis < 2; ++axis) {
                EXPECT_LE(query.getMin()(axis), lo(axis) - 2.f * texel);
                EXPECT_GE(query.getMax()(axis), hi(axis) + 2.f * texel);
                const float shift = cascade.view(axis, 3);
                const float start = slice.receiverBounds.getMin()(axis) + shift;
                const float end = slice.receiverBounds.getMax()(axis) + shift;
                EXPECT_NEAR(start - query.getMin()(axis), 2.f * texel, 1e-5f);
                EXPECT_NEAR(query.getMax()(axis) - end, 2.f * texel, 1e-5f);
            }
        }
    }
}

TEST(ShadowProjection, TightMapPadsEachAxisByTwoFinalTexels) {
    const auto projection = Geometry::ortho(-2.f, 4.f, -1.f, 3.f, 1.f, 100.f);
    const auto world = Geometry::translate<float>({10, -2, 4});
    for (uint32_t size : {5u, 64u, 511u, 2048u}) {
        const auto cascade = ShadowCascade::fit(world, projection, 1.f, 8.f, {0, 0, -1}, size, false);
        ASSERT_TRUE(cascade.isValid());
        EXPECT_FALSE(cascade.stabilized);
        EXPECT_EQ(cascade.mapResolution, size);
        EXPECT_EQ(cascade.projectionBounds.getMin(), cascade.receiverBounds.getMin());
        EXPECT_EQ(cascade.projectionBounds.getMax(), cascade.receiverBounds.getMax());
        const auto extent = cascade.projectionBounds.getSize();
        EXPECT_NEAR(extent.x() * (size - 4) / size, 6.f, 1e-4f);
        EXPECT_NEAR(extent.y() * (size - 4) / size, 4.f, 1e-4f);
        const auto vp = cascade.projection * cascade.view * world;
        for (float x : {-2.f, 4.f}) {
            for (float y : {-1.f, 3.f}) {
                const auto clip = vp * Vec4f{x, y, -1, 1};
                EXPECT_NEAR(std::abs(clip.x()), 1.f - 4.f / size, 2e-5f);
                EXPECT_NEAR(std::abs(clip.y()), 1.f - 4.f / size, 2e-5f);
            }
        }
    }
}

TEST(ShadowProjection, RejectsInvalidInput) {
    const auto world = Mat4x4f::identity();
    const auto projection = Geometry::perspective(Geometry::radians(65.f), 1.f, 1.f, 10.f);
    const Vec3f sun{0, -1, 0};
    const float nan = std::numeric_limits<float>::quiet_NaN();
    EXPECT_FALSE(ShadowCascade::fit(world, projection, 1, 10, {0, 0, 0}).isValid());
    EXPECT_FALSE(ShadowCascade::fit(world, projection, 1, 10, {nan, 1, 0}).isValid());
    EXPECT_FALSE(ShadowCascade::fit(world, projection, 1, nan, sun).isValid());
    EXPECT_FALSE(ShadowCascade::fit(world, projection, 5, 5, sun).isValid());
    EXPECT_FALSE(ShadowCascade::fit(world, projection, 5, 1, sun).isValid());
    EXPECT_FALSE(ShadowCascade::fit(world, Mat4x4f(0), 1, 10, sun).isValid());
    EXPECT_FALSE(ShadowCascade::fit(Mat4x4f(0), projection, 1, 10, sun).isValid());
}

class ShadowView final : public Render::View {
public:
    ShadowView() : View(nullptr) {}
    using View::updateShadowCascade;
    void destroy() override {}
    bool endFrame() override { return true; }
};

TEST(ShadowDebug, IndependentOfOtherViewsAndSnapshotUpdates) {
    using Mode = Render::ShadowDebugMode;
    ShadowView left;
    ShadowView right;
    EXPECT_EQ(left.getShadowDebugMode(), Mode::Normal);
    left.setShadowDebugMode(Mode::Cascades);
    right.setShadowDebugMode(Mode::Transitions);
    left.updateShadowCascade(Render::RenderScene{});
    EXPECT_EQ(left.getShadowDebugMode(), Mode::Cascades);
    EXPECT_EQ(right.getShadowDebugMode(), Mode::Transitions);
}

class DirectionalShadows : public testing::Test {
protected:
    Graphics graphics{"DirectionalShadows", {0, 1, 0}};
    TestRenderer renderer{graphics};
    Resource::SharedPtr<Scene::Scene> scene{Builder::Scene(renderer).build()};
    Scene::Node& sunNode{*scene->createSceneNode("sun")};
    ShadowView view;
    Render::RenderScene snapshot;
    Render::DirectionalShadowSettings settings;
    Resource::SharedPtr<Render::Light> sun;

    void SetUp() override {
        auto& root = scene->getRoot();
        auto& eye = *scene->createSceneNode("eye");
        root.attachChild(eye);
        Builder::Camera camera(renderer);
        camera.setFovY(65.f);
        camera.setAspectRatio(16.f / 9.f);
        camera.setZNear(0.05f);
        camera.setZFar(100.f);
        auto resource = camera.build();
        eye.attachCamera(resource);
        view.attachCamera(resource);

        root.attachChild(sunNode);
        Builder::Light builder(renderer);
        builder.setType(Render::Light::Type::Directional);
        builder.setDirection({0, -1, 0});
        settings.enabled = true;
        builder.setDirectionalShadowSettings(settings);
        sun = builder.build();
        sunNode.attachLight(sun);
    }

    void prepare() {
        snapshot.extract(*scene);
        view.updateShadowCascade(snapshot);
    }
};

TEST_F(DirectionalShadows, OptsInPerLightAndCapturesSettingsAtExtraction) {
    const auto defaults = Builder::Light(renderer).build()->getDirectionalShadowSettings();
    EXPECT_FALSE(defaults.enabled);
    EXPECT_EQ(defaults.resolution, 2048u);
    EXPECT_EQ(defaults.filter, Render::ShadowFilter::Hard);
    EXPECT_EQ(defaults.cascadeCount, 1u);
    EXPECT_FLOAT_EQ(defaults.splitLambda, 0.5f);
    EXPECT_FLOAT_EQ(defaults.transitionFraction, 0.1f);
    EXPECT_TRUE(defaults.stabilize);
    EXPECT_FLOAT_EQ(defaults.maxDistance, 30.f);
    snapshot.extract(*scene);
    sun->clearDirty();
    sun->setDirectionalShadowSettings(defaults);
    EXPECT_TRUE(sun->isDirty());
    view.updateShadowCascade(snapshot);
    ASSERT_TRUE(view.getShadowCascade().isValid());
    EXPECT_FLOAT_EQ(view.getShadowCascade().splitNear, 0.05f);
    EXPECT_FLOAT_EQ(view.getShadowCascade().splitFar, 30.f);
    prepare();
    EXPECT_FALSE(view.getShadowCascade().isValid());
}

TEST_F(DirectionalShadows, FilterUsesTheLightSnapshotWithoutChangingDepthOrCasters) {
    TestMesh mesh{Geometry::BoundingBoxf{{-1, 0, -5}, {1, 1, -3}}};
    scene->getRoot().attachMeshInstance(&mesh);
    prepare();
    const auto hard = view.getShadowCascade();
    ASSERT_FALSE(hard.casters.primitiveIndices.empty());
    for (auto filter : {Render::ShadowFilter::PCF2x2, Render::ShadowFilter::PCF3x3, Render::ShadowFilter::Hard}) {
        const auto previous = settings.filter;
        settings.filter = filter;
        sun->setDirectionalShadowSettings(settings);
        ASSERT_NE(snapshot.getShadowLight(), nullptr);
        EXPECT_EQ(snapshot.getShadowLight()->shadows.filter, previous);
        prepare();
        ASSERT_NE(snapshot.getShadowLight(), nullptr);
        EXPECT_EQ(snapshot.getShadowLight()->shadows.filter, filter);
        const auto& cascade = view.getShadowCascade();
        EXPECT_EQ(cascade.view, hard.view);
        EXPECT_EQ(cascade.projection, hard.projection);
        EXPECT_EQ(cascade.casters.primitiveIndices, hard.casters.primitiveIndices);
        EXPECT_EQ(cascade.getNormalizedDepthBias(), hard.getNormalizedDepthBias());
    }
}

TEST_F(DirectionalShadows, BiasFollowsTheSnapshotAndCanBeBypassedWithoutDisablingShadows) {
    prepare();
    const auto& cascade = view.getShadowCascade();
    ASSERT_TRUE(cascade.isValid());
    EXPECT_FLOAT_EQ(cascade.depthBiasTexels, 0.25f);
    EXPECT_FLOAT_EQ(cascade.slopeBias, 1.f);
    const auto projection = cascade.projection;
    const auto baseline = cascade.getNormalizedDepthBias();
    ASSERT_GT(baseline, 0.f);

    settings.depthBias *= 2.5f;
    settings.slopeBias = 2.5f;
    sun->setDirectionalShadowSettings(settings);
    view.updateShadowCascade(snapshot);
    EXPECT_FLOAT_EQ(cascade.getNormalizedDepthBias(), baseline);
    EXPECT_FLOAT_EQ(cascade.slopeBias, 1.f);
    prepare();
    EXPECT_FLOAT_EQ(cascade.getNormalizedDepthBias(), baseline * 2.5f);
    EXPECT_FLOAT_EQ(cascade.slopeBias, 2.5f);

    settings.biasEnabled = false;
    sun->setDirectionalShadowSettings(settings);
    prepare();
    EXPECT_EQ(cascade.projection, projection);
    EXPECT_EQ(cascade.mapResolution, settings.resolution);
    EXPECT_FLOAT_EQ(cascade.getNormalizedDepthBias(), 0.f);
    EXPECT_FLOAT_EQ(cascade.slopeBias, 0.f);
    settings.biasEnabled = true;
    sun->setDirectionalShadowSettings(settings);
    prepare();
    EXPECT_FLOAT_EQ(cascade.getNormalizedDepthBias(), baseline * 2.5f);
    EXPECT_FLOAT_EQ(cascade.slopeBias, 2.5f);
}

TEST_F(DirectionalShadows, ReceiverBiasUsesTheFinalDepthRangeAndTexelSize) {
    EXPECT_FLOAT_EQ(view.getShadowCascade().getNormalizedDepthBias(), 0.f);
    settings.stabilize = false;
    settings.depthBias = 1.f;
    settings.resolution = 512;
    sun->setDirectionalShadowSettings(settings);
    prepare();
    const auto& cascade = view.getShadowCascade();
    const auto extent = cascade.projectionBounds.getSize();
    const auto texel = (std::max)(extent.x(), extent.y()) / 512.f;
    const auto bias = cascade.getNormalizedDepthBias();
    EXPECT_FLOAT_EQ(bias, texel / (cascade.lightFar - cascade.lightNear));

    settings.resolution = 1024;
    sun->setDirectionalShadowSettings(settings);
    prepare();
    // The tight fit spans resolution - 4 usable texels, not the full map.
    const float finerTexel = texel * (512.f - 4.f) / (1024.f - 4.f);
    const float finerBias = finerTexel / (cascade.lightFar - cascade.lightNear);
    EXPECT_FLOAT_EQ(cascade.getNormalizedDepthBias(), finerBias);

    TestMesh upstream{Geometry::BoundingBoxf{{0, 40, -2}, {1, 41, -1}}};
    scene->getRoot().attachMeshInstance(&upstream);
    prepare();
    ASSERT_LT(cascade.lightNear, 0.f);
    EXPECT_LT(cascade.getNormalizedDepthBias(), finerBias);
    EXPECT_FLOAT_EQ(cascade.getNormalizedDepthBias() * (cascade.lightFar - cascade.lightNear), finerTexel);
}

TEST_F(DirectionalShadows, RejectsInvalidBiasTermsIndependently) {
    const auto& cascade = view.getShadowCascade();
    for (float invalid : {-1.f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
        settings.depthBias = invalid;
        settings.slopeBias = 1.f;
        sun->setDirectionalShadowSettings(settings);
        prepare();
        EXPECT_FLOAT_EQ(cascade.getNormalizedDepthBias(), 0.f);
        EXPECT_FLOAT_EQ(cascade.slopeBias, 1.f);

        settings.depthBias = 0.5f;
        settings.slopeBias = invalid;
        sun->setDirectionalShadowSettings(settings);
        prepare();
        EXPECT_GT(cascade.getNormalizedDepthBias(), 0.f);
        EXPECT_FLOAT_EQ(cascade.slopeBias, 0.f);
    }
}

TEST_F(DirectionalShadows, RequestsDepthStorageOnlyForValidCascadesEvenWithoutStabilization) {
    const auto initialResolution = settings.resolution;
    EXPECT_EQ(view.getShadowCascade().mapResolution, 0u);
    prepare();
    EXPECT_EQ(view.getShadowCascade().mapResolution, initialResolution);

    settings.stabilize = false;
    settings.resolution = 1024;
    sun->setDirectionalShadowSettings(settings);
    view.updateShadowCascade(snapshot);
    EXPECT_EQ(view.getShadowCascade().mapResolution, initialResolution);
    prepare();
    EXPECT_EQ(view.getShadowCascade().mapResolution, settings.resolution);

    settings.maxDistance = 0.f;
    sun->setDirectionalShadowSettings(settings);
    prepare();
    EXPECT_EQ(view.getShadowCascade().mapResolution, 0u);
    settings.maxDistance = 30.f;
    sun->setDirectionalShadowSettings(settings);
    prepare();
    EXPECT_EQ(view.getShadowCascade().mapResolution, settings.resolution);
    sun->setDirectionalShadowSettings({});
    prepare();
    EXPECT_EQ(view.getShadowCascade().mapResolution, 0u);
}

TEST_F(DirectionalShadows, RejectsMapsWithoutRoomForTheGuardAndClearsPreviousResults) {
    for (bool stable : {true, false}) {
        settings.stabilize = stable;
        const uint32_t minimum = stable ? 6u : 5u;
        settings.resolution = minimum;
        sun->setDirectionalShadowSettings(settings);
        prepare();
        ASSERT_TRUE(view.getShadowCascade().isValid());
        EXPECT_EQ(view.getShadowCascade().mapResolution, minimum);
        for (uint32_t size = minimum; size-- > 0;) {
            settings.resolution = size;
            sun->setDirectionalShadowSettings(settings);
            prepare();
            EXPECT_FALSE(view.getShadowCascade().isValid());
            EXPECT_EQ(view.getShadowCascade().mapResolution, 0u);
        }
    }
}

TEST_F(DirectionalShadows, StabilizationUsesSnapshotSettingsAndExtendsOnlyDepth) {
    sun->setDirection({0, 0, -1});
    auto* eye = view.getCamera()->getParent();
    eye->setPosition({2.25f, -1.5f, 0.f});
    const auto world = eye->getTransform();
    const auto projection = view.getCamera()->getProjectionMatrix();
    settings.resolution = 512;
    sun->setDirectionalShadowSettings(settings);
    snapshot.extract(*scene);
    settings.stabilize = false;
    sun->setDirectionalShadowSettings(settings);
    view.updateShadowCascade(snapshot);
    const auto stable = view.getShadowCascade();
    const auto expected = ShadowCascade::fit(world, projection, 0.05f, 30.f, {0, 0, -1}, 512);
    ASSERT_TRUE(stable.isValid());
    EXPECT_EQ(stable.projection * stable.view, expected.projection * expected.view);

    prepare();
    const auto tight = ShadowCascade::fit(world, projection, 0.05f, 30.f, {0, 0, -1}, 512, false);
    const auto& actual = view.getShadowCascade();
    EXPECT_EQ(actual.projection * actual.view, tight.projection * tight.view);
    EXPECT_NE(actual.projection, stable.projection);

    settings.stabilize = true;
    sun->setDirectionalShadowSettings(settings);
    TestMesh upstream{Geometry::BoundingBoxf{{0, -1, 50}, {2, 1, 51}}};
    scene->getRoot().attachMeshInstance(&upstream);
    prepare();
    ASSERT_TRUE(actual.isValid());
    EXPECT_EQ(actual.casters.primitiveIndices, (std::vector<std::size_t>{0}));
    EXPECT_NE(actual.projection(2, 2), stable.projection(2, 2));
    const auto before = stable.projection * stable.view;
    const auto after = actual.projection * actual.view;
    for (uint8_t col = 0; col < 4; ++col) {
        EXPECT_FLOAT_EQ(before(0, col), after(0, col));
        EXPECT_FLOAT_EQ(before(1, col), after(1, col));
    }
}

TEST_F(DirectionalShadows, FiltersLightTypesAndClearsStaleCascades) {
    prepare();
    ASSERT_TRUE(view.getShadowCascade().isValid());
    for (auto type : {Render::Light::Type::Ambient, Render::Light::Type::Point, Render::Light::Type::Spot}) {
        sun->setType(type);
        prepare();
        EXPECT_FALSE(view.getShadowCascade().isValid());
    }
    sun->setType(Render::Light::Type::Directional);
    prepare();
    EXPECT_TRUE(view.getShadowCascade().isValid());
    sunNode.attachLight(nullptr);
    prepare();
    EXPECT_FALSE(view.getShadowCascade().isValid());
}

TEST_F(DirectionalShadows, FollowsWorldSunRotationAndLiveCameraWhenCullingIsFrozen) {
    prepare();
    const auto initial = view.getShadowCascade();
    ASSERT_TRUE(initial.isValid());
    sunNode.setRotation(Geometry::radians(90.f), {0, 0, 1});
    prepare();
    const auto rotated = view.getShadowCascade();
    ASSERT_TRUE(rotated.isValid());
    EXPECT_NEAR(rotated.view(2, 0), -1.f, 1e-5f);
    EXPECT_NE(initial.view, rotated.view);

    view.setFrustumFrozen(true);
    view.getCamera()->getParent()->setPosition({0, 0, 50});
    view.updateShadowCascade(snapshot);
    EXPECT_TRUE(view.isFrustumFrozen());
    ASSERT_TRUE(view.getShadowCascade().isValid());
    EXPECT_NE(rotated.projection * rotated.view, view.getShadowCascade().projection * view.getShadowCascade().view);
    view.setFrustumCullingEnabled(false);
    view.updateShadowCascade(snapshot);
    EXPECT_TRUE(view.getShadowCascade().isValid());
    view.attachCamera(nullptr);
    EXPECT_FALSE(view.getShadowCascade().isValid());
}

TEST_F(DirectionalShadows, CameraAndSunCanQueryTheSameSnapshotIndependently) {
    using Box = Geometry::BoundingBoxf;
    TestMesh parts{Box{{-1, -1, -11}, {1, 1, -9}},    // Visible in both volumes.
                   Box{{5, 0, -2}, {6, 1, -1}},       // Outside the camera but between the sun and a receiver.
                   Box{{37, 0, -2}, {38, 1, -1}},     // In the stabilized square, outside the receivers.
                   Box{}};                              // Unknown bounds must stay visible.
    scene->getRoot().attachMeshInstance(&parts);
    sun->setDirection({0, 0, -1});
    prepare();
    ASSERT_TRUE(view.getShadowCascade().isValid());

    Render::Visibility camera, light;
    snapshot.computeVisibility(view.getCullingFrustum(), camera);
    snapshot.computeVisibility(view.getShadowCascade().frustum, light);
    EXPECT_EQ(camera.primitiveIndices, (std::vector<std::size_t>{0, 3}));
    EXPECT_EQ(light.primitiveIndices, (std::vector<std::size_t>{0, 1, 2, 3}));
    EXPECT_EQ(light.stats.invalidBounds, 1u);
    EXPECT_EQ(view.getShadowCascade().casters.primitiveIndices, (std::vector<std::size_t>{0, 1, 3}));
    EXPECT_EQ(camera.stats.culledPrimitiveSets, 2u);
}

TEST_F(DirectionalShadows, UsesTheFirstEnabledSunAndFitsEachViewSeparately) {
    const auto firstResolution = settings.resolution;
    auto other = Builder::Light(renderer).build();
    other->setType(Render::Light::Type::Directional);
    other->setDirection({1, 0, 0});
    settings.maxDistance = 8.f;
    settings.resolution = 512;
    other->setDirectionalShadowSettings(settings);
    scene->getRoot().attachLight(other);
    prepare();
    ASSERT_TRUE(view.getShadowCascade().isValid());
    EXPECT_FLOAT_EQ(view.getShadowCascade().splitFar, 30.f);

    ShadowView closeView;
    Builder::Camera camera(renderer);
    camera.setFovY(90.f);
    camera.setAspectRatio(1.f);
    camera.setZNear(1.f);
    camera.setZFar(5.f);
    auto eye = camera.build();
    scene->createSceneNode("other eye")->attachCamera(eye);
    closeView.attachCamera(eye);
    closeView.updateShadowCascade(snapshot);
    ASSERT_TRUE(closeView.getShadowCascade().isValid());
    EXPECT_FLOAT_EQ(closeView.getShadowCascade().splitFar, 5.f);
    EXPECT_EQ(closeView.getShadowCascade().mapResolution, firstResolution);
    EXPECT_FLOAT_EQ(view.getShadowCascade().splitFar, 30.f);

    sun->setDirectionalShadowSettings({});
    prepare();
    ASSERT_TRUE(view.getShadowCascade().isValid());
    EXPECT_FLOAT_EQ(view.getShadowCascade().splitFar, 8.f);
    EXPECT_EQ(view.getShadowCascade().mapResolution, 512u);
    EXPECT_EQ(closeView.getShadowCascade().mapResolution, firstResolution);
    EXPECT_FLOAT_EQ(view.getShadowCascade().view(2, 0), -1.f);
}

TEST_F(DirectionalShadows, ClampsToTheCameraAndRejectsUnsupportedSettings) {
    view.getCamera()->setZFar(12.f);
    prepare();
    ASSERT_TRUE(view.getShadowCascade().isValid());
    EXPECT_FLOAT_EQ(view.getShadowCascade().splitFar, 12.f);
    settings.maxDistance = 5.f;
    sun->setDirectionalShadowSettings(settings);
    prepare();
    EXPECT_FLOAT_EQ(view.getShadowCascade().splitFar, 5.f);
    for (float limit : {0.f, 0.05f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
        settings.maxDistance = limit;
        sun->setDirectionalShadowSettings(settings);
        prepare();
        EXPECT_FALSE(view.getShadowCascade().isValid());
    }
    settings.maxDistance = 10.f;
    settings.cascadeCount = Render::MaxShadowCascades + 1;
    sun->setDirectionalShadowSettings(settings);
    prepare();
    EXPECT_EQ(view.getShadowCascades().layout.count, 0u);
    EXPECT_FALSE(view.getShadowCascade().isValid());
    settings.cascadeCount = 1;
    settings.resolution = 0;
    sun->setDirectionalShadowSettings(settings);
    prepare();
    EXPECT_FALSE(view.getShadowCascade().isValid());
}

TEST_F(DirectionalShadows, SingleLayerMatchesTheOriginalFitAndCasterSelection) {
    TestMesh parts{Geometry::BoundingBoxf{{-1, 50, -6}, {1, 52, -4}}, Geometry::BoundingBoxf{}};
    scene->getRoot().attachMeshInstance(&parts);
    for (bool stable : {true, false}) {
        settings.stabilize = stable;
        sun->setDirectionalShadowSettings(settings);
        prepare();
        const auto& result = view.getShadowCascades();
        ASSERT_EQ(result.layout.count, 1u);
        const auto& actual = result.layers[0];
        EXPECT_EQ(&actual, &view.getShadowCascade());
        const auto camera = view.getCamera();
        auto reference = ShadowCascade::fit(camera->getParent()->getTransform(), camera->getProjectionMatrix(),
                                            0.05f, 30.f, {0, -1, 0}, settings.resolution, stable);
        reference.selectCasters(snapshot);
        reference.depthBiasTexels = settings.depthBias;
        EXPECT_EQ(actual.view, reference.view);
        EXPECT_EQ(actual.projection, reference.projection);
        EXPECT_EQ(actual.casters.primitiveIndices, reference.casters.primitiveIndices);
        EXPECT_EQ(actual.getNormalizedDepthBias(), reference.getNormalizedDepthBias());
    }
}

TEST_F(DirectionalShadows, FitsBothMapsAcrossTheEntireTransitionIncludingFilterMargins) {
    sun->setDirection({-0.45f, -1.f, 0.12f});
    settings.cascadeCount = 4;
    settings.resolution = 1024;
    sun->setDirectionalShadowSettings(settings);
    const auto& result = view.getShadowCascades();
    for (float yaw : {0.f, 41.f, 90.f, 179.f}) {
        auto* eye = view.getCamera()->getParent();
        eye->setRotation(Geometry::radians(yaw), {0, 1, 0});
        prepare();
        ASSERT_EQ(result.layout.count, 4u);
        for (uint8_t i = 0; i + 1 < result.layout.count; ++i) {
            const auto& split = result.layout.intervals[i];
            const auto& next = result.layers[i + 1];
            EXPECT_EQ(next.splitNear, split.blendStart);
            ASSERT_LT(next.splitNear, split.farDepth);
            for (float z : {split.blendStart, split.farDepth}) {
                const float h = z * std::tan(Geometry::radians(65.f) * 0.5f);
                const float w = h * 16.f / 9.f;
                for (const auto* layer : {&result.layers[i], &next}) {
                    ASSERT_TRUE(layer->isValid());
                    const auto matrix = layer->projection * layer->view * eye->getTransform();
                    for (float x : {-w, w}) {
                        for (float y : {-h, h}) {
                            const auto clip = matrix * Vec4f{x, y, -z, 1.f};
                            EXPECT_GE((1.f - std::abs(clip.x())) * 512.f, 2.f - 1e-3f);
                            EXPECT_GE((1.f - std::abs(clip.y())) * 512.f, 2.f - 1e-3f);
                            EXPECT_GE(clip.z(), -1e-5f);
                            EXPECT_LE(clip.z(), 1.f + 1e-5f);
                        }
                    }
                }
            }
        }
    }
}

TEST_F(DirectionalShadows, SharesOffScreenCastersAcrossTheBandAndReusesEachList) {
    using Box = Geometry::BoundingBoxf;
    TestMesh parts{Box{{-1, 0, -3}, {1, 1, -2}},         // First layer only.
                   Box{{-1, 40, -9.6f}, {1, 41, -9.4f}}, // Off camera, inside the blend band.
                   Box{{-1, 0, -16}, {1, 1, -15}},       // Second layer only.
                   Box{{-1, 0, -14}, {1, 1, -8}},        // Straddles the logical split.
                   Box{},                                 // Unknown bounds.
                   Box{{-1, 0, -24}, {1, 1, -23}}};      // Past both receiver volumes.
    scene->getRoot().attachMeshInstance(&parts);
    settings.cascadeCount = 2;
    settings.maxDistance = 20.f;
    settings.splitLambda = 0.f;
    settings.samplingEnabled = false; // Depth-only still needs all shadow lists.
    sun->setDirectionalShadowSettings(settings);
    prepare();

    const auto& result = view.getShadowCascades();
    ASSERT_EQ(result.layout.count, 2u);
    EXPECT_FALSE(view.getShadowCascade().isValid());
    Render::Visibility camera;
    snapshot.computeVisibility(view.getCullingFrustum(), camera);
    EXPECT_EQ(camera.primitiveIndices, (std::vector<std::size_t>{0, 2, 3, 4, 5}));
    const auto& a = result.layers[0];
    const auto& b = result.layers[1];
    EXPECT_EQ(a.casters.primitiveIndices, (std::vector<std::size_t>{0, 1, 3, 4}));
    EXPECT_EQ(b.casters.primitiveIndices, (std::vector<std::size_t>{1, 2, 3, 4}));
    for (const auto* layer : {&a, &b}) {
        EXPECT_EQ(layer->casters.stats.invalidBounds, 1u);
        EXPECT_EQ(layer->casters.stats.candidatePrimitiveSets, 6u);
        EXPECT_EQ(layer->casters.stats.culledPrimitiveSets, 2u);
        EXPECT_LT(layer->lightNear, 0.f);
        const float texel = layer->projectionBounds.getSize().x() / settings.resolution;
        EXPECT_FLOAT_EQ(layer->getNormalizedDepthBias(), settings.depthBias * texel / (layer->lightFar - layer->lightNear));
    }
    const auto* first = a.casters.primitiveIndices.data();
    const auto* second = b.casters.primitiveIndices.data();
    ASSERT_NE(first, second);

    // Disabling the second lookup retains the off-camera caster in both maps.
    const auto projection = b.projection;
    settings.samplingEnabled = true;
    settings.blendEnabled = false;
    sun->setDirectionalShadowSettings(settings);
    ASSERT_TRUE(snapshot.getShadowLight()->shadows.blendEnabled);
    prepare();
    ASSERT_FALSE(snapshot.getShadowLight()->shadows.blendEnabled);
    EXPECT_EQ(b.projection, projection);
    EXPECT_LT(b.splitNear, a.splitFar);
    EXPECT_EQ(b.casters.primitiveIndices, (std::vector<std::size_t>{1, 2, 3, 4}));

    settings.transitionFraction = 0.f;
    settings.biasEnabled = false;
    sun->setDirectionalShadowSettings(settings);
    view.updateShadowCascade(snapshot);
    EXPECT_EQ(b.casters.primitiveIndices, (std::vector<std::size_t>{1, 2, 3, 4}));
    prepare();
    EXPECT_EQ(a.splitFar, b.splitNear);
    EXPECT_EQ(a.casters.primitiveIndices, (std::vector<std::size_t>{0, 1, 3, 4}));
    EXPECT_EQ(b.casters.primitiveIndices, (std::vector<std::size_t>{2, 3, 4}));
    EXPECT_EQ(first, a.casters.primitiveIndices.data());
    EXPECT_EQ(second, b.casters.primitiveIndices.data());
    EXPECT_FLOAT_EQ(a.getNormalizedDepthBias(), 0.f);
    EXPECT_FLOAT_EQ(b.slopeBias, 0.f);

    scene->getRoot().setCastShadows(false);
    prepare();
    for (const auto* layer : {&a, &b}) {
        EXPECT_TRUE(layer->isValid());
        EXPECT_TRUE(layer->casters.primitiveIndices.empty());
        EXPECT_EQ(layer->casters.stats.candidatePrimitiveSets, 0u);
        EXPECT_EQ(layer->lightNear, 0.f);
    }
}

TEST_F(DirectionalShadows, KeepsIndependentLayoutsForPerspectiveAndOrthographicViews) {
    settings.cascadeCount = 3;
    settings.splitLambda = 1.f;
    sun->setDirectionalShadowSettings(settings);
    prepare();
    const auto& perspective = view.getShadowCascades();
    ASSERT_EQ(perspective.layout.count, 3u);
    EXPECT_NEAR(perspective.layers[0].splitFar, 0.421716f, 1e-5f);
    const auto original = perspective.layers[2].view;

    ShadowView other;
    Builder::Camera camera(renderer);
    camera.setType(Builder::Camera::Type::Orthographic);
    camera.setXMag(12.f);
    camera.setYMag(8.f);
    camera.setZNear(0.f);
    camera.setZFar(12.f);
    auto eye = camera.build();
    scene->createSceneNode("orthographic")->attachCamera(eye);
    other.attachCamera(eye);
    other.updateShadowCascade(snapshot);
    const auto& ortho = other.getShadowCascades();
    ASSERT_EQ(ortho.layout.count, 3u);
    EXPECT_FLOAT_EQ(ortho.layers[0].splitFar, 4.f);
    EXPECT_FLOAT_EQ(ortho.layers[1].splitFar, 8.f);
    EXPECT_FLOAT_EQ(ortho.layers[2].splitFar, 12.f);
    EXPECT_EQ(original, perspective.layers[2].view);
    EXPECT_FLOAT_EQ(perspective.layers[2].splitFar, 30.f);

    view.setFrustumFrozen(true);
    view.getCamera()->getParent()->setPosition({20, 0, 0});
    view.updateShadowCascade(snapshot);
    EXPECT_TRUE(view.isFrustumFrozen());
    EXPECT_NE(original, perspective.layers[2].view);
    other.attachCamera(nullptr);
    EXPECT_EQ(ortho.layout.count, 0u);
    EXPECT_EQ(perspective.layout.count, 3u);
}

TEST_F(DirectionalShadows, ShrinkingOrInvalidatingALayoutClearsInactiveLayers) {
    TestMesh mesh{Geometry::BoundingBoxf{}};
    scene->getRoot().attachMeshInstance(&mesh);
    const auto& result = view.getShadowCascades();
    using Error = Render::DirectionalShadowCascades::Error;
    const uint8_t counts[] = {4, 2, 1, 4, 0, 3, 5};
    for (uint8_t count : counts) {
        settings.cascadeCount = count;
        sun->setDirectionalShadowSettings(settings);
        prepare();
        const uint8_t expected = count > Render::MaxShadowCascades ? 0 : count;
        ASSERT_EQ(result.layout.count, expected);
        EXPECT_EQ(result.error, expected ? Error::None : Error::InvalidLayout);
        for (uint8_t i = 0; i < Render::MaxShadowCascades; ++i) {
            EXPECT_EQ(result.layers[i].isValid(), i < expected);
            EXPECT_EQ(result.layers[i].casters.primitiveIndices.size(), i < expected ? 1u : 0u);
            EXPECT_EQ(result.layers[i].mapResolution, i < expected ? settings.resolution : 0u);
        }
    }
    settings.cascadeCount = 4;
    sun->setDirectionalShadowSettings(settings);
    prepare();
    ASSERT_EQ(result.layout.count, 4u);
    settings.resolution = 5; // No space for the guard and snapping.
    sun->setDirectionalShadowSettings(settings);
    prepare();
    EXPECT_EQ(result.layout.count, 0u);
    EXPECT_EQ(result.error, Error::InvalidProjection);
    for (const auto& layer : result.layers) {
        EXPECT_FALSE(layer.isValid());
        EXPECT_TRUE(layer.casters.primitiveIndices.empty());
    }

    settings.enabled = false;
    sun->setDirectionalShadowSettings(settings);
    prepare();
    EXPECT_EQ(result.layout.count, 0u);
    EXPECT_EQ(result.error, Error::None);
}

TEST_F(DirectionalShadows, CastShadowsIsCapturedPerInstanceForEveryPrimitive) {
    using Box = Geometry::BoundingBoxf;
    TestMesh shared{Box{{-1, -1, -6}, {0, 1, -5}}, Box{{0, -1, -6}, {1, 1, -5}}};
    auto& root = scene->getRoot();
    auto& child = *scene->createSceneNode("other instance");
    root.attachChild(child);
    root.attachMeshInstance(&shared);
    child.attachMeshInstance(&shared);
    ASSERT_TRUE(root.getMeshInstance()->castShadows);
    child.setCastShadows(false);
    child.attachMeshInstance(&shared);
    snapshot.extract(*scene);
    child.setCastShadows(true);
    root.setCastShadows(false);
    view.updateShadowCascade(snapshot);

    const auto& parts = snapshot.getPrimitives();
    ASSERT_EQ(parts.size(), 4u);
    EXPECT_EQ(parts[0].primitiveSet, parts[2].primitiveSet);
    EXPECT_FALSE(parts[0].castShadows);
    EXPECT_FALSE(parts[1].castShadows);
    EXPECT_TRUE(parts[2].castShadows);
    EXPECT_TRUE(parts[3].castShadows);
    const auto& casters = view.getShadowCascade().casters;
    EXPECT_EQ(casters.primitiveIndices, (std::vector<std::size_t>{2, 3}));
    EXPECT_EQ(casters.stats.candidatePrimitiveSets, 2u);
    Render::Visibility camera;
    snapshot.computeVisibility(view.getCullingFrustum(), camera);
    EXPECT_EQ(camera.primitiveIndices, (std::vector<std::size_t>{0, 1, 2, 3}));

    prepare();
    EXPECT_EQ(casters.primitiveIndices, (std::vector<std::size_t>{0, 1}));
    root.detachMeshInstance();
    root.attachMeshInstance(&shared);
    EXPECT_TRUE(root.getMeshInstance()->castShadows);
}

TEST_F(DirectionalShadows, ExtendsOnlyDepthForUpstreamCastersOutsideTheCamera) {
    using Box = Geometry::BoundingBoxf;
    const auto projection = Geometry::ortho(-2.f, 2.f, -2.f, 2.f, 1.f, 10.f);
    auto cascade = ShadowCascade::fit(Mat4x4f::identity(), projection, 1.f, 10.f, {0, 0, -1});
    ASSERT_TRUE(cascade.isValid());
    const auto original = cascade.projection * cascade.view;
    TestMesh parts{Box{{-1, -1, 18}, {1, 1, 20}},       // Behind the camera, upstream of the receivers.
                   Box{{3, 0, 70}, {4, 1, 80}},         // Lateral X miss.
                   Box{{0, -4, 70}, {1, -3, 80}},       // Lateral Y miss.
                   Box{{-1, -1, -14}, {1, 1, -11}},     // Entirely downstream.
                   Box{{2, 0, -13}, {12, 1, -10}},      // Touches the X and far boundaries.
                   Box{{-1, -1, -6}, {1, 1, -4}}};      // Inside the slice.
    parts.setVertexCount(0, 12);
    parts.setVertexCount(1, 6);
    parts.setVertexCount(3, 9);
    scene->getRoot().attachMeshInstance(&parts);
    snapshot.extract(*scene);
    const auto& upstream = snapshot.getPrimitives()[0].worldBounds;
    EXPECT_FALSE(cascade.frustum.intersects(upstream));
    cascade.selectCasters(snapshot);

    ASSERT_TRUE(cascade.isValid());
    EXPECT_FALSE(cascade.stabilized);
    EXPECT_LT(cascade.lightNear, 0.f);
    EXPECT_NEAR((cascade.projection * Vec4f{0, 0, -cascade.lightNear, 1}).z(), 0.f, 1e-5f);
    EXPECT_NEAR((cascade.projection * Vec4f{0, 0, -cascade.lightFar, 1}).z(), 1.f, 1e-5f);
    EXPECT_EQ(cascade.casters.primitiveIndices, (std::vector<std::size_t>{0, 4, 5}));
    EXPECT_EQ(cascade.casters.stats.candidatePrimitiveSets, 6u);
    EXPECT_EQ(cascade.casters.stats.culledPrimitiveSets, 3u);
    EXPECT_EQ(cascade.casters.stats.candidateTriangles, 9u);
    EXPECT_EQ(cascade.casters.stats.culledTriangles, 5u);
    EXPECT_EQ(cascade.casters.stats.invalidBounds, 0u);
    EXPECT_TRUE(cascade.frustum.intersects(upstream));
    EXPECT_FALSE(cascade.frustum.intersects(snapshot.getPrimitives()[3].worldBounds));
    EXPECT_TRUE(cascade.casterBounds.contains(cascade.view * Vec3f{1, 1, 20}));
    EXPECT_FLOAT_EQ(cascade.casterBounds.getMax().x(), 12.f);
    EXPECT_NEAR(cascade.casterBounds.getMax().z(), 21.f, 1e-4f);
    const auto extended = cascade.projection * cascade.view;
    for (uint8_t col = 0; col < 4; ++col) {
        EXPECT_FLOAT_EQ(original(0, col), extended(0, col));
        EXPECT_FLOAT_EQ(original(1, col), extended(1, col));
    }
    const auto nearDepth = (extended * Vec4f{0, 0, 20, 1}).z();
    EXPECT_GE(nearDepth, 0.f);
    EXPECT_NEAR(nearDepth, 0.f, 1e-5f);
    EXPECT_NEAR((extended * Vec4f{0, 0, -10, 1}).z(), 1.f, 1e-5f);
}

TEST_F(DirectionalShadows, RejectsUnusedMapAreaButKeepsGuardContactsAndUpstreamCasters) {
    using Box = Geometry::BoundingBoxf;
    const auto projection = Geometry::ortho(-2.f, 2.f, -1.f, 1.f, 1.f, 10.f);
    auto cascade = ShadowCascade::fit(Mat4x4f::identity(), projection, 1.f, 10.f, {0, 0, -1}, 64);
    ASSERT_TRUE(cascade.isValid());
    const auto original = cascade.projection * cascade.view;
    const float texel = cascade.projectionBounds.getSize().x() / 64.f;
    const float edge = cascade.receiverBounds.getMax().x();
    TestMesh parts{
        Box{{-1, 0, 18}, {1, 1, 20}},                              // Upstream outside camera.
        Box{{3, 0, 50}, {4, 1, 80}},                               // Unused XY must not extend Z.
        Box{{0, -3, -6}, {1, -2, -5}},                             // Inside the map, outside the query.
        Box{{2.f + 1.75f * texel, 0, -5}, {3, 1, -4}},             // Guard only.
        Box{{edge, 0, -6}, {3, 1, -5}},                            // Exact lateral contact.
        Box{{2.f + 2.25f * texel, 0, -6}, {3, 1, -5}},             // Beyond the guard.
        Box{{-1, 0, -14}, {1, 1, -11}},                            // Downstream.
        Box{{0, 0, -11}, {1, 1, -10}},                             // Far boundary.
        Box{}                                                       // Unknown bounds.
    };
    scene->getRoot().attachMeshInstance(&parts);
    snapshot.extract(*scene);
    cascade.selectCasters(snapshot);

    ASSERT_TRUE(cascade.isValid());
    EXPECT_EQ(cascade.casters.primitiveIndices, (std::vector<std::size_t>{0, 3, 4, 7, 8}));
    EXPECT_EQ(cascade.casters.stats.invalidBounds, 1u);
    EXPECT_EQ(cascade.casters.stats.culledPrimitiveSets, 4u);
    EXPECT_TRUE(cascade.frustum.intersects(snapshot.getPrimitives()[2].worldBounds));
    EXPECT_FALSE(cascade.frustum.intersects(snapshot.getPrimitives()[1].worldBounds));
    EXPECT_NEAR(cascade.casterBounds.getMax().z(), 21.f, 1e-4f);
    const auto extended = cascade.projection * cascade.view;
    for (uint8_t col = 0; col < 4; ++col) {
        EXPECT_FLOAT_EQ(original(0, col), extended(0, col));
        EXPECT_FLOAT_EQ(original(1, col), extended(1, col));
    }
}

TEST_F(DirectionalShadows, KeepsUpstreamCastersInTheOuterBandAtAllFourCorners) {
    using Box = Geometry::BoundingBoxf;
    const auto projection = Geometry::ortho(-2.f, 2.f, -1.f, 1.f, 1.f, 10.f);
    for (bool stable : {true, false}) {
        auto cascade = ShadowCascade::fit(Mat4x4f::identity(), projection, 1.f, 10.f, {0, 0, -1}, 64, stable);
        ASSERT_TRUE(cascade.isValid());
        const Vec3f texel = cascade.projectionBounds.getSize() / 64.f;
        const float x = 2.f + 1.75f * texel.x();
        const float y = 1.f + 1.75f * texel.y();
        const float beyondX = 2.f + 2.25f * texel.x();
        const float beyondY = 1.f + 2.25f * texel.y();
        TestMesh parts{
            Box{{x, y, 4}, {x, y, 4}}, Box{{-x, y, 4}, {-x, y, 4}},
            Box{{x, -y, 4}, {x, -y, 4}}, Box{{-x, -y, 4}, {-x, -y, 4}},
            Box{{beyondX, 0, 30}, {beyondX, 0, 30}}, Box{{0, -beyondY, 30}, {0, -beyondY, 30}}
        };
        scene->getRoot().attachMeshInstance(&parts);
        snapshot.extract(*scene);
        cascade.selectCasters(snapshot);
        EXPECT_EQ(cascade.casters.primitiveIndices, (std::vector<std::size_t>{0, 1, 2, 3}));
        EXPECT_NEAR(cascade.casterBounds.getMax().z(), 5.f, 1e-4f);
        scene->getRoot().detachMeshInstance();
    }
}

TEST_F(DirectionalShadows, SelectsUpstreamForVerticalHorizontalAndObliqueRays) {
    using Box = Geometry::BoundingBoxf;
    const auto projection = Geometry::ortho(-2.f, 2.f, -2.f, 2.f, 1.f, 10.f);
    const Vec3f center{0, 0, -5};
    for (const Vec3f& ray : {Vec3f{0, -1, 0}, Vec3f{1, 0, 0}, Vec3f{-0.45f, -1, 0.55f}}) {
        const Vec3f before = center - ray * 30.f;
        const Vec3f after = center + ray * 30.f;
        TestMesh parts{Box{before, before}, Box{after, after}};
        scene->getRoot().attachMeshInstance(&parts);
        snapshot.extract(*scene);
        auto cascade = ShadowCascade::fit(Mat4x4f::identity(), projection, 1.f, 10.f, ray, 1024);
        ASSERT_TRUE(cascade.isValid());
        EXPECT_FALSE(cascade.frustum.intersects({before, before}));
        cascade.selectCasters(snapshot);
        EXPECT_EQ(cascade.casters.primitiveIndices, (std::vector<std::size_t>{0}));
        EXPECT_TRUE(cascade.frustum.intersects({before, before}));
        EXPECT_FALSE(cascade.frustum.intersects({after, after}));
        scene->getRoot().detachMeshInstance();
    }
}

TEST_F(DirectionalShadows, RecomputesDepthWhenACasterMovesAndClearsDisabledCascades) {
    auto& object = *scene->createSceneNode("moving caster");
    scene->getRoot().attachChild(object);
    sun->setDirection({0, 0, -1});
    prepare();
    const auto& cascade = view.getShadowCascade();
    ASSERT_TRUE(cascade.isValid());
    const auto initial = cascade.projection;
    EXPECT_TRUE(cascade.casters.primitiveIndices.empty());
    EXPECT_FALSE(cascade.casterBounds.isValid());

    TestMesh mesh{Geometry::BoundingBoxf{{-1, -1, -1}, {1, 1, 1}}};
    object.attachMeshInstance(&mesh);
    object.setPosition({0, 0, 55});
    prepare();
    EXPECT_NE(initial, cascade.projection);
    EXPECT_EQ(cascade.casters.primitiveIndices, (std::vector<std::size_t>{0}));
    EXPECT_TRUE(cascade.casterBounds.isValid());
    const auto* storage = cascade.casters.primitiveIndices.data();

    object.setPosition({80, 0, 55});
    prepare();
    EXPECT_TRUE(cascade.casters.primitiveIndices.empty());
    EXPECT_FALSE(cascade.casterBounds.isValid());
    EXPECT_EQ(initial, cascade.projection);
    object.setPosition({0, 0, -5});
    prepare();
    EXPECT_EQ(initial, cascade.projection);
    ASSERT_EQ(cascade.casters.primitiveIndices.size(), 1u);
    EXPECT_EQ(storage, cascade.casters.primitiveIndices.data());

    settings.enabled = false;
    sun->setDirectionalShadowSettings(settings);
    prepare();
    EXPECT_FALSE(cascade.isValid());
    EXPECT_TRUE(cascade.casters.primitiveIndices.empty());
    EXPECT_EQ(cascade.casters.stats.candidatePrimitiveSets, 0u);
    EXPECT_FALSE(cascade.casterBounds.isValid());
}

TEST_F(DirectionalShadows, KeepsUnknownBoundsWithFiniteFallbackAndResetsRepeatedQueries) {
    const auto projection = Geometry::ortho(-2.f, 2.f, -2.f, 2.f, 1.f, 10.f);
    auto cascade = ShadowCascade::fit(Mat4x4f::identity(), projection, 1.f, 10.f, {0, 0, -1});
    const auto initial = cascade.projection;
    TestMesh unknown{Geometry::BoundingBoxf{}};
    scene->getRoot().attachMeshInstance(&unknown);
    snapshot.extract(*scene);
    cascade.selectCasters(snapshot);
    ASSERT_TRUE(cascade.isValid());
    EXPECT_EQ(cascade.casters.primitiveIndices, (std::vector<std::size_t>{0}));
    EXPECT_EQ(cascade.casters.stats.invalidBounds, 1u);
    EXPECT_FALSE(cascade.casterBounds.isValid());
    EXPECT_NEAR(-1.f / cascade.projection(2, 2), 19.f, 1e-4f);

    scene->getRoot().setCastShadows(false);
    snapshot.extract(*scene);
    cascade.selectCasters(snapshot);
    EXPECT_TRUE(cascade.casters.primitiveIndices.empty());
    EXPECT_EQ(cascade.casters.stats.invalidBounds, 0u);
    EXPECT_EQ(cascade.casters.stats.candidatePrimitiveSets, 0u);
    EXPECT_EQ(initial, cascade.projection);
}

TEST_F(DirectionalShadows, FrozenCameraCullingDoesNotFreezeTheCasterList) {
    TestMesh mesh{Geometry::BoundingBoxf{{-1, -1, -6}, {1, 1, -4}}};
    scene->getRoot().attachMeshInstance(&mesh);
    sun->setDirection({0, 0, -1});
    prepare();
    const auto& casters = view.getShadowCascade().casters;
    ASSERT_EQ(casters.primitiveIndices.size(), 1u);
    view.setFrustumFrozen(true);
    view.getCamera()->getParent()->setPosition({100, 0, 0});
    prepare();
    Render::Visibility camera;
    snapshot.computeVisibility(view.getCullingFrustum(), camera);
    ASSERT_EQ(camera.primitiveIndices.size(), 1u);
    EXPECT_TRUE(casters.primitiveIndices.empty());

    view.setFrustumCullingEnabled(false);
    prepare();
    EXPECT_TRUE(casters.primitiveIndices.empty());
    view.getCamera()->getParent()->setPosition({0, 0, 0});
    prepare();
    EXPECT_EQ(casters.primitiveIndices, (std::vector<std::size_t>{0}));
}

} // namespace
} // Graphics
} // lug
