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

class RecordingQueue final : public Render::Queue {
public:
    struct Draw {
        const Scene::Node* node;
        const Render::Mesh::PrimitiveSet* primitive;
        const Render::Material* material;
    };

    void addPrimitiveSet(const Scene::Node& node, const Render::Mesh::PrimitiveSet& primitive,
                         const Resource::SharedPtr<Render::Material>& material, const Renderer&) override {
        draws.push_back({&node, &primitive, material.get()});
    }
    void addLight(Scene::Node& node) override { lights.push_back(&node); }
    void addSkyBox(Resource::SharedPtr<Render::SkyBox> sky) override { skyBox = sky.get(); }
    void clear() override {
        draws.clear();
        lights.clear();
        skyBox = nullptr;
    }

    std::vector<Draw> draws;
    std::vector<const Scene::Node*> lights;
    const Render::SkyBox* skyBox{nullptr};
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
    RecordingQueue queue;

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
        queue.clear();
        return target.getCamera()->update(renderer, target, queue);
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
    ASSERT_EQ(queue.draws.size(), 2u);
    EXPECT_EQ(queue.draws[0].primitive, &parts.getPrimitiveSets()[1]);
    EXPECT_EQ(queue.draws[0].material, &second);
    EXPECT_EQ(queue.draws[1].primitive, &parts.getPrimitiveSets()[2]);
    EXPECT_EQ(queue.draws[1].material, &third);

    view.setFrustumCullingEnabled(false);
    collect(view);
    ASSERT_EQ(queue.draws.size(), 3u);
    EXPECT_EQ(queue.draws[0].material, &material);
}

TEST_F(FrustumCulling, MissingMaterialDoesNotShiftSubsequentPrimitives) {
    TestMesh parts{inside, inside, inside};
    Render::Material last{"last"};
    parts.setMaterial(1, material);
    parts.setMaterial(2, last);
    child("parts").attachMeshInstance(&parts);
    collect(view);
    ASSERT_EQ(queue.draws.size(), 2u);
    EXPECT_EQ(queue.draws[0].material, &material);
    EXPECT_EQ(queue.draws[1].material, &last);
}

TEST_F(FrustumCulling, KeepsUnknownAndPartiallyVisibleBounds) {
    TestMesh parts{Box{}, Box{{-1, -1, -2}, {1, 1, 1}}, outside};
    child("parts").attachMeshInstance(&parts, &material);
    collect(view);
    ASSERT_EQ(queue.draws.size(), 2u);
    EXPECT_EQ(queue.draws[0].primitive, &parts.getPrimitiveSets()[0]);
    EXPECT_EQ(queue.draws[1].primitive, &parts.getPrimitiveSets()[1]);
}

TEST_F(FrustumCulling, SharedMeshUsesInstanceBoundsAndMaterialOverrides) {
    auto& a = child("a");
    auto& b = child("b");
    Render::Material other{"override"};
    a.attachMeshInstance(&mesh);
    b.attachMeshInstance(&mesh, &other);
    b.setPosition({20, 0, 0});
    collect(view);
    ASSERT_EQ(queue.draws.size(), 1u);
    EXPECT_EQ(queue.draws.front().node, &a);
    a.setPosition({20, 0, 0});
    b.setPosition({0, 0, 0});
    collect(view);
    ASSERT_EQ(queue.draws.size(), 1u);
    EXPECT_EQ(queue.draws.front().node, &b);
    EXPECT_EQ(queue.draws.front().material, &other);
}

TEST_F(FrustumCulling, RejectedParentDoesNotHideChildrenLightsOrSkyBox) {
    auto& parent = child("parent");
    auto& leaf = *scene->createSceneNode("leaf");
    parent.attachChild(leaf);
    parent.attachMeshInstance(&mesh);
    leaf.attachMeshInstance(&mesh);
    parent.setPosition({20, 0, 0});
    leaf.setPosition({-20, 0, 0});
    parent.attachLight(Builder::Light(renderer).build());
    struct TestSkyBox final : Render::SkyBox {
        TestSkyBox() : SkyBox("sky") {}
        Resource::SharedPtr<SkyBox> createIrradianceMap(Renderer&) const override { return nullptr; }
        Resource::SharedPtr<SkyBox> createPrefilteredMap(Renderer&) const override { return nullptr; }
    } sky;
    scene->setSkyBox(&sky);
    collect(view);
    ASSERT_EQ(queue.draws.size(), 1u);
    EXPECT_EQ(queue.draws.front().node, &leaf);
    ASSERT_EQ(queue.lights.size(), 1u);
    EXPECT_EQ(queue.lights.front(), &parent);
    EXPECT_EQ(queue.skyBox, &sky);
}

TEST_F(FrustumCulling, UpdatesAfterCameraMotionAndProjectionChanges) {
    child("model").attachMeshInstance(&mesh);
    auto camera = view.getCamera();
    collect(view);
    EXPECT_EQ(queue.draws.size(), 1u);
    camera->getParent()->setPosition({20, 0, 0});
    collect(view);
    EXPECT_TRUE(queue.draws.empty());
    camera->getParent()->setPosition({0, 0, 0});
    camera->setZFar(3.0f);
    collect(view);
    EXPECT_TRUE(queue.draws.empty());
    camera->setZFar(20.0f);
    collect(view);
    EXPECT_EQ(queue.draws.size(), 1u);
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
    EXPECT_EQ(queue.draws.size(), 1u);
    wide.setFrustumFrozen(true);
    wide.getInfo().viewport.extent.width = 0.5f;
    wide.update();
    collect(wide);
    EXPECT_EQ(queue.draws.size(), 1u);
    wide.setFrustumFrozen(false);
    collect(wide);
    EXPECT_TRUE(queue.draws.empty());
}

TEST_F(FrustumCulling, VisibilityAndSettingsAreIndependentPerView) {
    TestView other;
    attachCamera(other, "second camera");
    other.getCamera()->getParent()->setPosition({20, 0, 0});
    TestMesh parts{inside, outside};
    child("parts").attachMeshInstance(&parts, &material);
    collect(view);
    ASSERT_EQ(queue.draws.size(), 1u);
    EXPECT_EQ(queue.draws.front().primitive, &parts.getPrimitiveSets()[0]);
    collect(other);
    ASSERT_EQ(queue.draws.size(), 1u);
    EXPECT_EQ(queue.draws.front().primitive, &parts.getPrimitiveSets()[1]);
    other.setFrustumCullingEnabled(false);
    collect(other);
    EXPECT_EQ(queue.draws.size(), 2u);
    collect(view);
    ASSERT_EQ(queue.draws.size(), 1u);
    EXPECT_EQ(queue.draws.front().primitive, &parts.getPrimitiveSets()[0]);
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
    EXPECT_GE(stats.queueBuildTimeMs, 0.f);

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
    object.setPosition({20, 0, 0});
    EXPECT_EQ(collect(view).culledPrimitiveSets, 1u);
    view.setFrustumFrozen(false);
    EXPECT_EQ(collect(view).culledPrimitiveSets, 0u);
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

TEST_F(FrustumCulling, ExtractedVisibilityMatchesQueueOrderMaterialsAndCounters) {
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
    Render::RenderScene snapshot;
    snapshot.extract(*scene);
    Render::Visibility visible;
    for (bool enabled : {true, false}) {
        view.setFrustumCullingEnabled(enabled);
        const auto expected = collect(view);
        snapshot.computeVisibility(view.getCullingFrustum(), visible);
        EXPECT_EQ(visible.stats.candidatePrimitiveSets, expected.candidatePrimitiveSets);
        EXPECT_EQ(visible.stats.culledPrimitiveSets, expected.culledPrimitiveSets);
        EXPECT_EQ(visible.stats.candidateTriangles, expected.candidateTriangles);
        EXPECT_EQ(visible.stats.culledTriangles, expected.culledTriangles);
        EXPECT_EQ(visible.stats.invalidBounds, expected.invalidBounds);
        EXPECT_EQ(visible.primitiveIndices.size(), expected.candidatePrimitiveSets - expected.culledPrimitiveSets);

        std::size_t draw = 0;
        for (auto index : visible.primitiveIndices) {
            ASSERT_LT(index, snapshot.getPrimitives().size());
            const auto& part = snapshot.getPrimitives()[index];
            if (part.material) {
                ASSERT_LT(draw, queue.draws.size());
                EXPECT_EQ(part.primitiveSet, queue.draws[draw].primitive);
                EXPECT_EQ(part.material.get(), queue.draws[draw].material);
                EXPECT_EQ(part.worldTransform, queue.draws[draw].node->getTransform());
                ++draw;
            }
        }
        EXPECT_EQ(draw, queue.draws.size());
    }
}

TEST_F(FrustumCulling, FrozenQueryUsesFreshObjectBoundsAcrossExtractions) {
    auto& object = child("moving");
    object.attachMeshInstance(&mesh);
    Render::RenderScene snapshot;
    Render::Visibility visible;
    view.setFrustumFrozen(true);
    view.getCamera()->getParent()->setPosition({20, 0, 0});
    snapshot.extract(*scene);
    snapshot.computeVisibility(view.getCullingFrustum(), visible);
    EXPECT_EQ(visible.primitiveIndices.size(), 1u);

    object.setPosition({20, 0, 0});
    snapshot.extract(*scene);
    snapshot.computeVisibility(view.getCullingFrustum(), visible);
    EXPECT_TRUE(visible.primitiveIndices.empty());
    view.setFrustumFrozen(false);
    snapshot.computeVisibility(view.getCullingFrustum(), visible);
    EXPECT_EQ(visible.primitiveIndices.size(), 1u);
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
