#include <gtest/gtest.h>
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
    EXPECT_EQ(defaults.resolution, 1024u);
    EXPECT_EQ(defaults.cascadeCount, 1u);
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
                   Box{{50, 0, -2}, {51, 1, -1}},     // Beyond the light's X extent.
                   Box{}};                              // Unknown bounds must stay visible.
    scene->getRoot().attachMeshInstance(&parts);
    sun->setDirection({0, 0, -1});
    prepare();
    ASSERT_TRUE(view.getShadowCascade().isValid());

    Render::Visibility camera, light;
    snapshot.computeVisibility(view.getCullingFrustum(), camera);
    snapshot.computeVisibility(view.getShadowCascade().frustum, light);
    EXPECT_EQ(camera.primitiveIndices, (std::vector<std::size_t>{0, 3}));
    EXPECT_EQ(light.primitiveIndices, (std::vector<std::size_t>{0, 1, 3}));
    EXPECT_EQ(light.stats.invalidBounds, 1u);
    EXPECT_EQ(view.getShadowCascade().casters.primitiveIndices, light.primitiveIndices);
    EXPECT_EQ(camera.stats.culledPrimitiveSets, 2u);
}

TEST_F(DirectionalShadows, UsesTheFirstEnabledSunAndFitsEachViewSeparately) {
    auto other = Builder::Light(renderer).build();
    other->setType(Render::Light::Type::Directional);
    other->setDirection({1, 0, 0});
    settings.maxDistance = 8.f;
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
    EXPECT_FLOAT_EQ(view.getShadowCascade().splitFar, 30.f);

    sun->setDirectionalShadowSettings({});
    prepare();
    ASSERT_TRUE(view.getShadowCascade().isValid());
    EXPECT_FLOAT_EQ(view.getShadowCascade().splitFar, 8.f);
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
    settings.cascadeCount = 2;
    sun->setDirectionalShadowSettings(settings);
    prepare();
    EXPECT_FALSE(view.getShadowCascade().isValid());
    settings.cascadeCount = 1;
    settings.resolution = 0;
    sun->setDirectionalShadowSettings(settings);
    prepare();
    EXPECT_FALSE(view.getShadowCascade().isValid());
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
        auto cascade = ShadowCascade::fit(Mat4x4f::identity(), projection, 1.f, 10.f, ray);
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
