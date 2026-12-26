#include <gtest/gtest.h>
#include <lug/Graphics/Builder/Light.hpp>
#include <lug/Graphics/Render/FrameScenes.hpp>
#include <lug/Graphics/Render/RenderScene.hpp>
#include <lug/Math/Geometry/Transform.hpp>
#include "SceneTest.hpp"

namespace lug {
namespace Graphics {
namespace {

using Box = Math::Geometry::BoundingBoxf;
using Frustum = Math::Geometry::Frustumf;

class RenderScene : public testing::Test {
protected:
    const Box inside{{-1, -1, -6}, {1, 1, -4}};
    const Box outside{{19, -1, -6}, {21, 1, -4}};
    Render::Material material{"default"};
    TestMesh mesh{inside};
    Graphics graphics{"RenderScene", {0, 1, 0}};
    TestRenderer renderer{graphics};
    Resource::SharedPtr<Scene::Scene> scene{Builder::Scene(renderer).build()};
    Scene::Node& root{scene->getRoot()};
    Render::RenderScene snapshot;
};

TEST_F(RenderScene, ExtractsOnlyAttachedInstancesIncludingRootInQueueOrder) {
    auto& child = *scene->createSceneNode("child");
    root.attachChild(child);
    root.setPosition({3, 0, 0});
    child.setPosition({17, 0, 0});
    Render::Material other{"override"};
    mesh.setMaterial(0, material);
    root.attachMeshInstance(&mesh);
    child.attachMeshInstance(&mesh, &other);
    scene->createSceneNode("detached")->attachMeshInstance(&mesh);

    snapshot.extract(*scene);
    const auto& parts = snapshot.getPrimitives();
    ASSERT_EQ(parts.size(), 2u);
    EXPECT_EQ(parts[0].primitiveSet, &mesh.getPrimitiveSets()[0]);
    EXPECT_EQ(parts[0].primitiveSet, parts[1].primitiveSet);
    EXPECT_EQ(parts[0].material.get(), &other);
    EXPECT_EQ(parts[1].material.get(), &material);
    EXPECT_EQ(parts[0].worldTransform, child.getTransform());
    EXPECT_EQ(parts[1].worldTransform, root.getTransform());
    EXPECT_EQ(parts[0].worldBounds.getCenter(), (Math::Vec3f{20, 0, -5}));
    EXPECT_EQ(parts[1].worldBounds.getCenter(), (Math::Vec3f{3, 0, -5}));
}

TEST_F(RenderScene, ViewsOfTheSameSceneReuseOneExtractionUntilTheNextFrame) {
    root.attachMeshInstance(&mesh, &material);
    Render::FrameScenes scenes;
    scenes.beginFrame();
    const auto& first = scenes.getOrExtract(*scene);
    ASSERT_EQ(first.getPrimitives().size(), 1u);
    root.setPosition({20, 0, 0});
    const auto& second = scenes.getOrExtract(*scene);
    EXPECT_EQ(&first, &second);
    EXPECT_EQ(second.getPrimitives()[0].worldBounds.getCenter().x(), 0.f);

    scenes.beginFrame();
    const auto& next = scenes.getOrExtract(*scene);
    ASSERT_EQ(next.getPrimitives().size(), 1u);
    EXPECT_EQ(next.getPrimitives()[0].worldBounds.getCenter().x(), 20.f);
}

TEST_F(RenderScene, InterleavedViewsKeepIndependentScenesAndCanChangeOrder) {
    auto other = Builder::Scene(renderer).build();
    root.attachMeshInstance(&mesh, &material);
    other->getRoot().attachLight(Builder::Light(renderer).build());
    Render::FrameScenes scenes;
    scenes.beginFrame();
    const auto& first = scenes.getOrExtract(*scene);
    const auto* primitive = first.getPrimitives().data();
    const auto& second = scenes.getOrExtract(*other);
    EXPECT_NE(&first, &second);
    EXPECT_TRUE(second.getPrimitives().empty());
    EXPECT_EQ(second.getLights().size(), 1u);
    EXPECT_EQ(&first, &scenes.getOrExtract(*scene));
    EXPECT_EQ(first.getPrimitives().data(), primitive);
    EXPECT_TRUE(first.getLights().empty());

    scenes.beginFrame();
    EXPECT_TRUE(scenes.getOrExtract(*other).getPrimitives().empty());
    EXPECT_EQ(scenes.getOrExtract(*scene).getPrimitives().size(), 1u);
}

TEST_F(RenderScene, CopiesWorldDataUntilTheNextExtraction) {
    root.attachMeshInstance(&mesh);
    snapshot.extract(*scene);
    const auto transform = root.getTransform();
    root.setPosition({20, 0, 0});
    ASSERT_EQ(root.getMeshInstance()->worldBounds[0].getCenter().x(), 20.f);
    ASSERT_EQ(snapshot.getPrimitives().size(), 1u);
    EXPECT_EQ(snapshot.getPrimitives()[0].worldTransform, transform);
    EXPECT_EQ(snapshot.getPrimitives()[0].worldBounds.getCenter().x(), 0.f);

    snapshot.extract(*scene);
    ASSERT_EQ(snapshot.getPrimitives().size(), 1u);
    EXPECT_EQ(snapshot.getPrimitives()[0].worldTransform, root.getTransform());
    EXPECT_EQ(snapshot.getPrimitives()[0].worldBounds.getCenter().x(), 20.f);
}

TEST_F(RenderScene, CapturesWorldLightsWithoutCameraDistanceFilteringAndReplacesSkyBox) {
    struct TestSkyBox final : Render::SkyBox {
        TestSkyBox() : SkyBox("sky") {}
        Resource::SharedPtr<SkyBox> createIrradianceMap(Renderer&) const override { return nullptr; }
        Resource::SharedPtr<SkyBox> createPrefilteredMap(Renderer&) const override { return nullptr; }
    } sky;
    scene->setSkyBox(&sky);
    auto& point = *scene->createSceneNode("far light");
    root.attachChild(point);
    point.setPosition({200, 0, 0});
    auto lamp = Builder::Light(renderer).build();
    lamp->setType(Render::Light::Type::Point);
    lamp->setDistance(1.f);
    point.attachLight(lamp);
    auto sun = Builder::Light(renderer).build();
    sun->setType(Render::Light::Type::Directional);
    sun->setDirection({0, -1, 0});
    root.attachLight(sun);
    root.setRotation(Math::Geometry::radians(90.f), {0, 0, 1});

    snapshot.extract(*scene);
    ASSERT_EQ(snapshot.getLights().size(), 2u);
    EXPECT_EQ(snapshot.getLights()[0].data.position, point.getAbsolutePosition());
    EXPECT_EQ(snapshot.getLights()[0].data.distance, 1.f);
    EXPECT_EQ(snapshot.getLights()[1].data.type, static_cast<uint32_t>(Render::Light::Type::Directional));
    EXPECT_NEAR(snapshot.getLights()[1].data.direction.x(), 1.f, 1e-5f);
    EXPECT_EQ(snapshot.getSkyBox().get(), &sky);

    point.setParent(nullptr);
    root.attachLight(nullptr);
    scene->setSkyBox(nullptr);
    snapshot.extract(*scene);
    EXPECT_TRUE(snapshot.getLights().empty());
    EXPECT_EQ(snapshot.getSkyBox().get(), nullptr);
}

TEST_F(RenderScene, IndependentCameraAndLightQueriesKeepDifferentInstancesAndUnknownBounds) {
    TestMesh parts{inside, outside, Box{}};
    parts.setVertexCount(0, 6);
    parts.setVertexCount(1, 15);
    parts.setVertexCount(2, 3);
    root.attachMeshInstance(&parts, &material);
    snapshot.extract(*scene);
    const auto camera = Frustum::fromViewProjection(Math::Geometry::perspective(Math::Geometry::radians(90.f), 1.f, 1.f, 10.f));
    const auto light = Frustum::fromViewProjection(Math::Geometry::ortho(18.f, 22.f, -2.f, 2.f, 1.f, 10.f));
    Render::Visibility cameraResult, lightResult;
    snapshot.computeVisibility(camera, cameraResult);
    snapshot.computeVisibility(light, lightResult);

    EXPECT_EQ(cameraResult.primitiveIndices, (std::vector<std::size_t>{0, 2}));
    EXPECT_EQ(lightResult.primitiveIndices, (std::vector<std::size_t>{1, 2}));
    EXPECT_EQ(cameraResult.stats.culledTriangles, 5u);
    EXPECT_EQ(lightResult.stats.culledTriangles, 2u);
    for (const auto* result : {&cameraResult, &lightResult}) {
        EXPECT_EQ(result->stats.candidatePrimitiveSets, 3u);
        EXPECT_EQ(result->stats.culledPrimitiveSets, 1u);
        EXPECT_EQ(result->stats.candidateTriangles, 8u);
        EXPECT_EQ(result->stats.invalidBounds, 1u);
    }
}

TEST_F(RenderScene, ResetsIndicesAndCountersAcrossQueriesAndEmptyFrames) {
    TestMesh parts{outside, Box{}};
    parts.setVertexCount(0, 9);
    root.attachMeshInstance(&parts);
    snapshot.extract(*scene);
    Render::Visibility result;
    snapshot.computeVisibility(Frustum::fromViewProjection(Math::Mat4x4f::identity()), result);
    EXPECT_EQ(result.stats.culledTriangles, 3u);
    EXPECT_EQ(result.stats.invalidBounds, 1u);

    snapshot.computeVisibility({}, result);
    EXPECT_EQ(result.primitiveIndices, (std::vector<std::size_t>{0, 1}));
    EXPECT_EQ(result.stats.candidatePrimitiveSets, 2u);
    EXPECT_EQ(result.stats.candidateTriangles, 3u);
    EXPECT_EQ(result.stats.culledPrimitiveSets, 0u);
    EXPECT_EQ(result.stats.culledTriangles, 0u);
    EXPECT_EQ(result.stats.invalidBounds, 1u);

    root.detachMeshInstance();
    snapshot.extract(*scene);
    snapshot.computeVisibility({}, result);
    EXPECT_TRUE(snapshot.getPrimitives().empty());
    EXPECT_TRUE(result.primitiveIndices.empty());
    EXPECT_EQ(result.stats.candidatePrimitiveSets, 0u);
    EXPECT_EQ(result.stats.candidateTriangles, 0u);
    EXPECT_EQ(result.stats.invalidBounds, 0u);
}

} // namespace
} // Graphics
} // lug
