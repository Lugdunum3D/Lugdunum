#include <gtest/gtest.h>
#include <lug/Graphics/Builder/Camera.hpp>
#include <lug/Graphics/Builder/Light.hpp>
#include <lug/Graphics/Render/RenderScene.hpp>
#include <lug/Graphics/Render/Target.hpp>
#include "SceneTest.hpp"

namespace lug {
namespace Graphics {
namespace {

using Box = Math::Geometry::BoundingBoxf;

class TestView final : public Render::View {
public:
    explicit TestView(const Render::Target* target = nullptr) : View(target) {}
    void destroy() override {}
    bool endFrame() override { return true; }
};

class FrustumCulling : public testing::Test {
protected:
    const Box inside{{-1, -1, -6}, {1, 1, -4}};
    const Box outside{{19, -1, -6}, {21, 1, -4}};
    Render::Material material{"default"};
    TestMesh mesh{inside};
    Graphics graphics{"FrustumCulling", {0, 1, 0}};
    TestRenderer renderer{graphics};
    Resource::SharedPtr<Scene::Scene> scene{Builder::Scene(renderer).build()};
    TestView view;
    Render::RenderScene snapshot;
    Render::Visibility visible;

    Scene::Node& child(const char* name) {
        auto& node = *scene->createSceneNode(name);
        scene->getRoot().attachChild(node);
        return node;
    }

    void attachCamera(TestView& target, const char* name) {
        Builder::Camera builder(renderer);
        builder.setFovY(90.0f);
        builder.setAspectRatio(1.0f);
        builder.setZNear(1.0f);
        builder.setZFar(20.0f);
        auto camera = builder.build();
        child(name).attachCamera(camera);
        target.attachCamera(camera);
    }

    void SetUp() override {
        mesh.setMaterial(0, material);
        attachCamera(view, "camera");
    }

    RenderStats::Culling collect(TestView& target) {
        snapshot.extract(*scene);
        snapshot.computeVisibility(target.getCullingFrustum(), visible);
        return visible.stats;
    }
};

TEST_F(FrustumCulling, KeepsOriginalMaterialIndicesAfterRejection) {
    TestMesh parts{outside, inside, inside};
    Render::Material second{"second"}, third{"third"};
    parts.setMaterial(0, material);
    parts.setMaterial(1, second);
    parts.setMaterial(2, third);
    child("parts").attachMeshInstance(&parts);
    ASSERT_TRUE(view.isFrustumCullingEnabled());
    collect(view);
    EXPECT_EQ(visible.primitiveIndices, (std::vector<std::size_t>{1, 2}));
    const auto& primitives = snapshot.getPrimitives();
    ASSERT_EQ(primitives.size(), 3u);
    EXPECT_EQ(primitives[1].primitiveSet, &parts.getPrimitiveSets()[1]);
    EXPECT_EQ(primitives[1].material.get(), &second);
    EXPECT_EQ(primitives[2].primitiveSet, &parts.getPrimitiveSets()[2]);
    EXPECT_EQ(primitives[2].material.get(), &third);

    view.setFrustumCullingEnabled(false);
    collect(view);
    EXPECT_EQ(visible.primitiveIndices, (std::vector<std::size_t>{0, 1, 2}));
    EXPECT_EQ(snapshot.getPrimitives().at(0).material.get(), &material);
}

TEST_F(FrustumCulling, MissingMaterialDoesNotShiftSubsequentPrimitives) {
    TestMesh parts{inside, inside, inside};
    Render::Material last{"last"};
    parts.setMaterial(1, material);
    parts.setMaterial(2, last);
    child("parts").attachMeshInstance(&parts);
    collect(view);
    // Visibility is geometric. Only the Vulkan queue skips missing materials.
    EXPECT_EQ(visible.primitiveIndices, (std::vector<std::size_t>{0, 1, 2}));
    const auto& primitives = snapshot.getPrimitives();
    ASSERT_EQ(primitives.size(), 3u);
    EXPECT_EQ(primitives[0].material.get(), nullptr);
    EXPECT_EQ(primitives[1].material.get(), &material);
    EXPECT_EQ(primitives[2].material.get(), &last);
}

TEST_F(FrustumCulling, KeepsUnknownAndPartiallyVisibleBounds) {
    TestMesh parts{Box{}, Box{{-1, -1, -2}, {1, 1, 1}}, outside};
    child("parts").attachMeshInstance(&parts, &material);
    collect(view);
    EXPECT_EQ(visible.primitiveIndices, (std::vector<std::size_t>{0, 1}));
}

TEST_F(FrustumCulling, SharedMeshUsesInstanceBoundsAndMaterialOverrides) {
    auto& a = child("a");
    auto& b = child("b");
    Render::Material other{"override"};
    a.attachMeshInstance(&mesh);
    b.attachMeshInstance(&mesh, &other);
    b.setPosition({20, 0, 0});
    collect(view);
    EXPECT_EQ(visible.primitiveIndices, (std::vector<std::size_t>{0}));
    EXPECT_EQ(snapshot.getPrimitives().at(0).worldTransform, a.getTransform());
    a.setPosition({20, 0, 0});
    b.setPosition({0, 0, 0});
    collect(view);
    EXPECT_EQ(visible.primitiveIndices, (std::vector<std::size_t>{1}));
    EXPECT_EQ(snapshot.getPrimitives().at(1).worldTransform, b.getTransform());
    EXPECT_EQ(snapshot.getPrimitives().at(1).material.get(), &other);
}

TEST_F(FrustumCulling, RejectedParentDoesNotHideChildrenLightsOrSkyBox) {
    auto& parent = child("parent");
    auto& leaf = *scene->createSceneNode("leaf");
    parent.attachChild(leaf);
    parent.attachMeshInstance(&mesh);
    leaf.attachMeshInstance(&mesh);
    parent.setPosition({20, 0, 0});
    leaf.setPosition({-20, 0, 0});
    Builder::Light lamp{renderer};
    lamp.setType(Render::Light::Type::Point);
    parent.attachLight(lamp.build());
    struct TestSkyBox final : Render::SkyBox {
        TestSkyBox() : SkyBox("sky") {}
        Resource::SharedPtr<SkyBox> createIrradianceMap(Renderer&) const override { return nullptr; }
        Resource::SharedPtr<SkyBox> createPrefilteredMap(Renderer&) const override { return nullptr; }
    } sky;
    scene->setSkyBox(&sky);
    collect(view);
    EXPECT_EQ(visible.primitiveIndices, (std::vector<std::size_t>{0}));
    EXPECT_EQ(snapshot.getPrimitives().at(0).worldTransform, leaf.getTransform());
    ASSERT_EQ(snapshot.getLights().size(), 1u);
    EXPECT_EQ(snapshot.getLights().front().data.position, parent.getAbsolutePosition());
    EXPECT_EQ(snapshot.getSkyBox().get(), &sky);
}

TEST_F(FrustumCulling, UpdatesAfterCameraMotionAndProjectionChanges) {
    child("model").attachMeshInstance(&mesh);
    auto camera = view.getCamera();
    collect(view);
    EXPECT_EQ(visible.primitiveIndices.size(), 1u);
    camera->getParent()->setPosition({20, 0, 0});
    collect(view);
    EXPECT_TRUE(visible.primitiveIndices.empty());
    camera->getParent()->setPosition({0, 0, 0});
    camera->setZFar(3.0f);
    collect(view);
    EXPECT_TRUE(visible.primitiveIndices.empty());
    camera->setZFar(20.0f);
    collect(view);
    EXPECT_EQ(visible.primitiveIndices.size(), 1u);
}

TEST_F(FrustumCulling, CameraProvidedAtInitializationTracksViewportAspect) {
    struct TestTarget final : Render::Target {
        Render::View* createView(Render::View::InitInfo&) override { return nullptr; }
        bool render() override { return true; }
        uint16_t getWidth() const override { return 800; }
        uint16_t getHeight() const override { return 400; }
    } target;
    TestView wide(&target);
    Builder::Camera builder(renderer);
    builder.setFovY(90.0f);
    builder.setZNear(1.0f);
    builder.setZFar(20.0f);
    Render::View::InitInfo info{};
    info.viewport.extent = {1.0f, 1.0f};
    info.camera = builder.build();
    child("wide camera").attachCamera(info.camera);
    wide.init(info);

    // At depth 5 this box fits a 2:1 viewport, but lies beyond the square view.
    TestMesh side{Box{{7, -1, -5}, {8, 1, -5}}};
    child("side").attachMeshInstance(&side, &material);
    collect(wide);
    EXPECT_EQ(visible.primitiveIndices.size(), 1u);
    wide.setFrustumFrozen(true);
    wide.getInfo().viewport.extent.width = 0.5f;
    wide.update();
    collect(wide);
    EXPECT_EQ(visible.primitiveIndices.size(), 1u);
    wide.setFrustumFrozen(false);
    collect(wide);
    EXPECT_TRUE(visible.primitiveIndices.empty());
}

TEST_F(FrustumCulling, VisibilityAndSettingsAreIndependentPerView) {
    TestView other;
    attachCamera(other, "second camera");
    other.getCamera()->getParent()->setPosition({20, 0, 0});
    TestMesh parts{inside, outside};
    child("parts").attachMeshInstance(&parts, &material);
    snapshot.extract(*scene);
    Render::Visibility otherVisible;
    snapshot.computeVisibility(view.getCullingFrustum(), visible);
    snapshot.computeVisibility(other.getCullingFrustum(), otherVisible);
    EXPECT_EQ(visible.primitiveIndices, (std::vector<std::size_t>{0}));
    EXPECT_EQ(otherVisible.primitiveIndices, (std::vector<std::size_t>{1}));
    other.setFrustumCullingEnabled(false);
    snapshot.computeVisibility(other.getCullingFrustum(), otherVisible);
    EXPECT_EQ(otherVisible.primitiveIndices, (std::vector<std::size_t>{0, 1}));
    EXPECT_EQ(visible.primitiveIndices, (std::vector<std::size_t>{0}));
    EXPECT_TRUE(view.isFrustumCullingEnabled());
}

TEST_F(FrustumCulling, CountsCandidatesBeforeRejectionAndAccumulatesAcrossViews) {
    TestMesh parts{inside, outside, Box{}};
    parts.setVertexCount(0, 6);
    parts.setVertexCount(1, 15);
    parts.setVertexCount(2, 3);
    child("parts").attachMeshInstance(&parts, &material);
    const auto stats = collect(view);
    EXPECT_EQ(stats.candidatePrimitiveSets, 3u);
    EXPECT_EQ(stats.invalidBounds, 1u);
    EXPECT_EQ(stats.culledPrimitiveSets, 1u);
    EXPECT_EQ(stats.candidateTriangles, 8u);
    EXPECT_EQ(stats.culledTriangles, 5u);
    EXPECT_EQ(stats.queueBuildTimeMs, 0.f);

    TestView other;
    attachCamera(other, "unfiltered");
    other.setFrustumCullingEnabled(false);
    const auto unfiltered = collect(other);
    EXPECT_EQ(unfiltered.candidatePrimitiveSets, 3u);
    EXPECT_EQ(unfiltered.culledPrimitiveSets, 0u);
    EXPECT_EQ(unfiltered.invalidBounds, 1u);
    EXPECT_EQ(unfiltered.culledTriangles, 0u);
    RenderStats::Frame frame;
    frame.culling += stats;
    frame.culling += unfiltered;
    EXPECT_EQ(frame.culling.candidatePrimitiveSets, 6u);
    EXPECT_EQ(frame.culling.culledPrimitiveSets, 1u);
    EXPECT_EQ(frame.culling.candidateTriangles, 16u);
    EXPECT_EQ(frame.culling.culledTriangles, 5u);
    EXPECT_EQ(frame.culling.invalidBounds, 2u);
}

TEST_F(FrustumCulling, FreezesTheVolumeButKeepsTestingMovingInstances) {
    auto& object = child("moving");
    object.attachMeshInstance(&mesh);
    view.setFrustumFrozen(true);
    ASSERT_TRUE(view.isFrustumFrozen());
    auto camera = view.getCamera();
    const auto initialView = camera->getViewMatrix();
    camera->getParent()->setPosition({20, 0, 0});
    EXPECT_NE(initialView, camera->getViewMatrix());
    view.setFrustumFrozen(true); // Repeating the request must not recapture.
    EXPECT_EQ(collect(view).culledPrimitiveSets, 0u);
    EXPECT_EQ(visible.primitiveIndices, (std::vector<std::size_t>{0}));
    object.setPosition({20, 0, 0});
    EXPECT_EQ(collect(view).culledPrimitiveSets, 1u);
    EXPECT_TRUE(visible.primitiveIndices.empty());
    view.setFrustumFrozen(false);
    snapshot.computeVisibility(view.getCullingFrustum(), visible);
    EXPECT_EQ(visible.stats.culledPrimitiveSets, 0u);
    EXPECT_EQ(visible.primitiveIndices, (std::vector<std::size_t>{0}));
}

TEST_F(FrustumCulling, DisablingOrReplacingTheCameraReleasesTheFrozenVolume) {
    TestView other;
    other.setFrustumFrozen(true);
    EXPECT_FALSE(other.isFrustumFrozen());
    view.setFrustumFrozen(true);
    view.setFrustumCullingEnabled(false);
    EXPECT_FALSE(view.isFrustumFrozen());
    view.setFrustumFrozen(true);
    EXPECT_FALSE(view.isFrustumFrozen());
    view.setFrustumCullingEnabled(true);
    view.setFrustumFrozen(true);
    ASSERT_TRUE(view.isFrustumFrozen());
    attachCamera(view, "replacement");
    EXPECT_FALSE(view.isFrustumFrozen());
    view.setFrustumFrozen(true);
    view.attachCamera(nullptr);
    EXPECT_FALSE(view.isFrustumFrozen());
    EXPECT_FALSE(view.getCullingFrustum().isValid());
}

TEST_F(FrustumCulling, KeepsMaterialFallbackAndInstanceOrderAcrossCullingModes) {
    TestMesh parts{outside, inside, inside, Box{}};
    parts.setVertexCount(0, 9);
    parts.setVertexCount(1, 6);
    parts.setVertexCount(2, 3);
    Render::Material other{"override"};
    child("parts").attachMeshInstance(&parts);
    // Material 1 falls back to the mesh, material 2 stays missing.
    parts.setMaterial(1, material);
    parts.setMaterial(3, material);
    child("instance").attachMeshInstance(&mesh, &other);
    snapshot.extract(*scene);
    const auto& primitives = snapshot.getPrimitives();
    ASSERT_EQ(primitives.size(), 5u);
    EXPECT_EQ(primitives[1].material.get(), &material);
    EXPECT_EQ(primitives[2].material.get(), nullptr);
    EXPECT_EQ(primitives[3].material.get(), &material);
    EXPECT_EQ(primitives[4].material.get(), &other);

    snapshot.computeVisibility(view.getCullingFrustum(), visible);
    EXPECT_EQ(visible.primitiveIndices, (std::vector<std::size_t>{1, 2, 3, 4}));
    EXPECT_EQ(visible.stats.candidatePrimitiveSets, 5u);
    EXPECT_EQ(visible.stats.candidateTriangles, 6u);
    EXPECT_EQ(visible.stats.culledTriangles, 3u);
    EXPECT_EQ(visible.stats.invalidBounds, 1u);
    view.setFrustumCullingEnabled(false);
    snapshot.computeVisibility(view.getCullingFrustum(), visible);
    EXPECT_EQ(visible.primitiveIndices, (std::vector<std::size_t>{0, 1, 2, 3, 4}));
    EXPECT_EQ(visible.stats.culledTriangles, 0u);
}

TEST(PrimitiveTriangles, CountsIndicesOrVerticesByTopology) {
    using Primitive = Render::Mesh::PrimitiveSet;
    Primitive part;
    EXPECT_EQ(part.getTriangleCount(), 0u);
    Primitive::Attribute positions{}, indices{};
    positions.buffer.elementsCount = 9;
    part.position = &positions;
    EXPECT_EQ(part.getTriangleCount(), 3u);
    indices.buffer.elementsCount = 12;
    part.indices = &indices;
    EXPECT_EQ(part.getTriangleCount(), 4u);
    for (auto mode : {Primitive::Mode::TriangleStrip, Primitive::Mode::TriangleFan}) {
        part.mode = mode;
        indices.buffer.elementsCount = 12;
        EXPECT_EQ(part.getTriangleCount(), 10u);
        indices.buffer.elementsCount = 1;
        EXPECT_EQ(part.getTriangleCount(), 0u);
    }
    part.indices = nullptr;
    part.mode = Primitive::Mode::Lines;
    EXPECT_EQ(part.getTriangleCount(), 0u);
}

} // namespace
} // Graphics
} // lug
