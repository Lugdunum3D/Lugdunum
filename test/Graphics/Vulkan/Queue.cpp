#include <gtest/gtest.h>
#include <lug/Graphics/Builder/Light.hpp>
#include <lug/Graphics/Vulkan/Render/Queue.hpp>
#include "../SceneTest.hpp"

namespace lug {
namespace Graphics {
namespace {

class VulkanQueue : public testing::Test {
protected:
    Graphics graphics{"VulkanQueue", {0, 1, 0}};
    TestRenderer renderer{graphics};
    Resource::SharedPtr<Scene::Scene> scene{Builder::Scene(renderer).build()};
    Render::RenderScene snapshot;
    Render::Visibility visible;
    Vulkan::Render::Queue queue;

    void SetUp() override {
        renderer.setDisplayMode(Renderer::DisplayMode::Full);
        renderer.setAntialiasing(Renderer::Antialiasing::NoAA);
    }

    void extract() {
        snapshot.extract(*scene);
        snapshot.computeVisibility({}, visible);
    }
};

TEST_F(VulkanQueue, FiltersLightsForEachEyeAndRetainsExtractedData) {
    auto lamp = Builder::Light(renderer).build();
    lamp->setType(Render::Light::Type::Point);
    lamp->setDistance(2.f);
    auto& node = *scene->createSceneNode("lamp");
    scene->getRoot().attachChild(node);
    node.setPosition({5, 0, 0});
    node.attachLight(lamp);
    scene->getRoot().attachLight(Builder::Light(renderer).build());
    extract();

    queue.build(snapshot, visible, {0, 0, 0}, renderer);
    ASSERT_EQ(queue.getLights().size(), 1u);
    node.setPosition({10, 0, 0});
    queue.build(snapshot, visible, {3, 0, 0}, renderer);
    ASSERT_EQ(queue.getLights().size(), 2u);
    EXPECT_EQ(queue.getLights()[0].position.x(), 5.f);
    extract();
    queue.build(snapshot, visible, {3, 0, 0}, renderer);
    EXPECT_EQ(queue.getLights().size(), 1u);
}

TEST_F(VulkanQueue, UsesNodeRangeEvenWhenTheShaderDoesNotNeedIt) {
    auto ambient = Builder::Light(renderer).build();
    ambient->setType(Render::Light::Type::Ambient);
    ambient->setDistance(5.f);
    scene->getRoot().attachLight(ambient);
    scene->getRoot().setPosition({20, 0, 0});
    extract();
    queue.build(snapshot, visible, {0, 0, 0}, renderer);
    EXPECT_TRUE(queue.getLights().empty());
    queue.build(snapshot, visible, {20, 0, 0}, renderer);
    ASSERT_EQ(queue.getLights().size(), 1u);
    EXPECT_EQ(queue.getLights()[0].distance, 0.f);
}

TEST_F(VulkanQueue, RetainsMoreThanOneLightBatchAndSkipsMissingMaterials) {
    TestMesh mesh{Math::Geometry::BoundingBoxf{}};
    scene->getRoot().attachMeshInstance(&mesh);
    auto light = Builder::Light(renderer).build();
    light->setType(Render::Light::Type::Point);
    light->setDistance(0.f);
    for (int i = 0; i < 51; ++i) {
        auto& node = *scene->createSceneNode("lamp");
        scene->getRoot().attachChild(node);
        node.attachLight(light);
        node.setPosition({static_cast<float>(i), 0, 0});
    }
    extract();
    queue.build(snapshot, visible, {0, 0, 0}, renderer);
    ASSERT_EQ(queue.getLights().size(), 51u);
    EXPECT_EQ(queue.getLights().back().position.x(), 50.f);
    EXPECT_EQ(visible.primitiveIndices.size(), 1u);
    EXPECT_TRUE(queue.getPrimitiveSets().empty());
    queue.clear();
    EXPECT_TRUE(queue.getLights().empty());
}

} // namespace
} // Graphics
} // lug
