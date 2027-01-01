#include <gtest/gtest.h>
#include <limits>
#include <lug/Graphics/Builder/Light.hpp>
#include <lug/Graphics/Builder/Material.hpp>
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

    // Only the pipeline identifier is needed to batch these parts on the CPU.
    struct BatchMesh final : Render::Mesh {
        Vulkan::Render::Mesh::PrimitiveSetData data{};

        BatchMesh(Render::Material& first, Render::Material& last) : Mesh("batch") {
            _primitiveSets.resize(4);
            for (auto& part : _primitiveSets) {
                part._data = &data;
            }
            _primitiveSets[0].material = &first;
            _primitiveSets[0].localBounds = {{2, 2, 2}, {3, 3, 3}};
            _primitiveSets[1].material = &first;
            _primitiveSets[3].material = &last;
        }
    };

    void SetUp() override {
        renderer.setDisplayMode(Renderer::DisplayMode::Full);
        renderer.setAntialiasing(Renderer::Antialiasing::NoAA);
    }

    void extract() {
        snapshot.extract(*scene);
        snapshot.computeVisibility({}, visible);
    }
};

static Math::Geometry::Frustumf viewAt(float x) {
    auto matrix = Math::Mat4x4f::identity();
    matrix(0, 3) = -x;
    return Math::Geometry::Frustumf::fromViewProjection(matrix);
}

TEST_F(VulkanQueue, FiltersLightsPerViewAndRetainsExtractedData) {
    auto lamp = Builder::Light(renderer).build();
    lamp->setType(Render::Light::Type::Point);
    lamp->setDistance(2.f);
    auto& node = *scene->createSceneNode("lamp");
    scene->getRoot().attachChild(node);
    node.setPosition({5, 0, 0});
    node.attachLight(lamp);
    scene->getRoot().attachLight(Builder::Light(renderer).build());
    extract();

    queue.build(snapshot, visible, viewAt(0), renderer);
    ASSERT_EQ(queue.getLights().size(), 1u);
    node.setPosition({10, 0, 0});
    queue.build(snapshot, visible, viewAt(2), renderer);
    ASSERT_EQ(queue.getLights().size(), 2u);
    EXPECT_EQ(queue.getLights()[0].position.x(), 5.f);
    extract();
    queue.build(snapshot, visible, viewAt(2), renderer);
    EXPECT_EQ(queue.getLights().size(), 1u);
}

TEST_F(VulkanQueue, OnlyLocalLightsWithFinitePositiveRangeAreCulled) {
    using Type = Render::Light::Type;
    for (auto type : {Type::Ambient, Type::Directional, Type::Point, Type::Spot}) {
        auto light = Builder::Light(renderer).build();
        light->setType(type);
        scene->getRoot().attachLight(light);
        scene->getRoot().setPosition({20, 0, 0});
        const bool local = type == Type::Point || type == Type::Spot;
        const float infinity = std::numeric_limits<float>::infinity();
        for (auto range : {0.f, 5.f, infinity, -1.f, -infinity, std::numeric_limits<float>::quiet_NaN()}) {
            light->setDistance(range);
            extract();
            if (local && !(range >= 0.f)) {
                EXPECT_TRUE(snapshot.getLights().empty());
                continue;
            }
            const float radius = local && range != infinity ? range : 0.f;
            queue.build(snapshot, visible, viewAt(0), renderer);
            EXPECT_EQ(queue.getLights().size(), radius > 0.f ? 0u : 1u);
            queue.build(snapshot, visible, {}, renderer);
            ASSERT_EQ(queue.getLights().size(), 1u);
            EXPECT_EQ(queue.getLights()[0].distance, radius);
        }
    }
}

TEST_F(VulkanQueue, KeepsSharedSunInstancesDistinct) {
    auto sun = Builder::Light(renderer).build();
    sun->setType(Render::Light::Type::Directional);
    Render::DirectionalShadowSettings settings;
    settings.enabled = true;
    sun->setDirectionalShadowSettings(settings);
    auto& first = *scene->createSceneNode("first");
    scene->getRoot().attachChild(first);
    first.attachLight(sun);
    scene->getRoot().attachLight(sun);
    extract();
    queue.build(snapshot, visible, viewAt(8), renderer);
    ASSERT_EQ(queue.getLights().size(), 2u);
    EXPECT_EQ(queue.getShadowLightIndex(), 0);
}

TEST_F(VulkanQueue, DepthOnlyPreservesTheSunAndCasterSelectionButSkipsSampling) {
    auto sun = Builder::Light(renderer).build();
    sun->setType(Render::Light::Type::Directional);
    scene->getRoot().attachLight(sun);
    Render::DirectionalShadowSettings settings;
    settings.enabled = true;
    for (bool sample : {true, false, true}) {
        settings.samplingEnabled = sample;
        sun->setDirectionalShadowSettings(settings);
        extract();
        ASSERT_NE(snapshot.getShadowLight(), nullptr);
        queue.build(snapshot, visible, viewAt(0), renderer);
        ASSERT_EQ(queue.getLights().size(), 1u);
        EXPECT_EQ(queue.getShadowLightIndex(), sample ? 0 : -1);
    }
    settings.enabled = false;
    sun->setDirectionalShadowSettings(settings);
    extract();
    EXPECT_EQ(snapshot.getShadowLight(), nullptr);
    queue.build(snapshot, visible, viewAt(0), renderer);
    EXPECT_EQ(queue.getShadowLightIndex(), -1);
}

TEST_F(VulkanQueue, RemapsTheShadowOwnerAfterFilteringAndAfterDisablingItsShadows) {
    auto add = [&](const char* name, Render::Light::Type type, float distance) {
        auto light = Builder::Light(renderer).build();
        light->setType(type);
        light->setDistance(distance);
        Render::DirectionalShadowSettings settings;
        settings.enabled = true;
        light->setDirectionalShadowSettings(settings);
        auto& node = *scene->createSceneNode(name);
        scene->getRoot().attachChild(node);
        node.attachLight(light);
        return light;
    };
    add("point", Render::Light::Type::Point, 1.f);
    auto sun = add("sun", Render::Light::Type::Directional, 5.f);
    add("other", Render::Light::Type::Directional, 0.f);
    extract();
    ASSERT_EQ(snapshot.getShadowLight(), &snapshot.getLights()[1]);
    queue.build(snapshot, visible, viewAt(0), renderer);
    EXPECT_EQ(queue.getShadowLightIndex(), 1);
    queue.build(snapshot, visible, viewAt(8), renderer);
    ASSERT_EQ(queue.getLights().size(), 2u);
    EXPECT_EQ(queue.getShadowLightIndex(), 0);

    sun->setDirectionalShadowSettings({});
    extract();
    ASSERT_EQ(snapshot.getShadowLight(), &snapshot.getLights()[2]);
    queue.build(snapshot, visible, viewAt(0), renderer);
    EXPECT_EQ(queue.getShadowLightIndex(), 2);
    queue.clear();
    EXPECT_EQ(queue.getShadowLightIndex(), -1);
}

TEST_F(VulkanQueue, ShadowLightUsesItsIndexInTheWholeView) {
    auto lamp = Builder::Light(renderer).build();
    lamp->setType(Render::Light::Type::Point);
    lamp->setDistance(0.f);
    for (int i = 0; i < 51; ++i) {
        auto& node = *scene->createSceneNode("lamp");
        scene->getRoot().attachChild(node);
        node.attachLight(lamp);
    }
    auto sun = Builder::Light(renderer).build();
    sun->setType(Render::Light::Type::Directional);
    scene->getRoot().attachLight(sun);
    extract();
    EXPECT_EQ(snapshot.getShadowLight(), nullptr);
    queue.build(snapshot, visible, viewAt(0), renderer);
    EXPECT_EQ(queue.getShadowLightIndex(), -1);

    Render::DirectionalShadowSettings settings;
    settings.enabled = true;
    sun->setDirectionalShadowSettings(settings);
    extract();
    queue.build(snapshot, visible, viewAt(0), renderer);
    ASSERT_EQ(queue.getLights().size(), 52u);
    EXPECT_EQ(queue.getShadowLightIndex(), 51);

    scene->getRoot().attachLight(nullptr);
    extract();
    EXPECT_EQ(snapshot.getShadowLight(), nullptr);
}

TEST_F(VulkanQueue, PreservesDrawOrderAfterCullingAndSkippingMissingMaterials) {
    auto first = Builder::Material(renderer).build();
    auto last = Builder::Material(renderer).build();
    BatchMesh mesh{*first, *last};
    scene->getRoot().attachMeshInstance(&mesh);
    snapshot.extract(*scene);
    const auto frustum = Math::Geometry::Frustumf::fromViewProjection(Math::Mat4x4f::identity());
    snapshot.computeVisibility(frustum, visible);
    ASSERT_EQ(visible.primitiveIndices, (std::vector<std::size_t>{1, 2, 3}));

    queue.build(snapshot, visible, viewAt(0), renderer);
    ASSERT_EQ(queue.getPrimitiveSets().size(), 1u);
    const auto& draws = queue.getPrimitiveSets().begin()->second;
    ASSERT_EQ(draws.size(), 2u);
    EXPECT_EQ(draws[0].primitive, &snapshot.getPrimitives()[1]);
    EXPECT_EQ(draws[0].material, first.get());
    EXPECT_EQ(draws[1].primitive, &snapshot.getPrimitives()[3]);
    EXPECT_EQ(draws[1].material, last.get());
}

TEST_F(VulkanQueue, AlphaToCoverageSeparatesOnlyMaskedDrawsWithMsaa) {
    Builder::Material builder(renderer);
    auto opaque = builder.build();
    builder.setAlphaCutoff(0.5f);
    auto masked = builder.build();
    BatchMesh mesh{*masked, *opaque};
    scene->getRoot().attachMeshInstance(&mesh);
    extract();

    using AA = Renderer::Antialiasing;
    const auto check = [&](AA aa, bool enabled, bool split) {
        renderer.setAntialiasing(aa);
        renderer.setAlphaToCoverageEnabled(enabled);
        queue.build(snapshot, visible, viewAt(0), renderer);
        const auto& batches = queue.getPrimitiveSets();
        ASSERT_EQ(batches.size(), split ? 2u : 1u);
        size_t draws = 0;
        for (const auto& batch : batches) {
            const bool covered = batch.first.getModelExtraPart().alphaToCoverage;
            for (const auto& draw : batch.second) {
                EXPECT_EQ(covered, split && draw.material == masked.get());
                ++draws;
            }
        }
        EXPECT_EQ(draws, 3u);
    };
    check(AA::NoAA, true, false);
    check(AA::MSAA4X, false, false);
    check(AA::MSAA4X, true, true);
    check(AA::MSAA4X, false, false);
}

TEST_F(VulkanQueue, RetainsAllLightsAndSkipsMissingMaterials) {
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
    queue.build(snapshot, visible, viewAt(0), renderer);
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
