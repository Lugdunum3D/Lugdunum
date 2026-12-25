#include <gtest/gtest.h>
#include <initializer_list>
#include <lug/Graphics/Builder/Scene.hpp>
#include <lug/Graphics/Graphics.hpp>
#include <lug/Math/Geometry/Trigonometry.hpp>

namespace lug {
namespace Graphics {
namespace {

using Box = Math::Geometry::BoundingBoxf;
using Math::Vec3f;

// Exercise the real scene builder and resource manager without opening a window.
class TestRenderer final : public Renderer {
public:
    explicit TestRenderer(Graphics& graphics) : Renderer(graphics, Type::Vulkan) {
        _resourceManager = std::make_unique<ResourceManager>(*this);
    }

    bool beginInit(const std::string&, const Core::Version&, const InitInfo&) override { return false; }
    bool finishInit() override { return false; }
    bool beginFrame(const System::Time&) override { return false; }
    bool endFrame() override { return false; }
    Render::Window* createWindow(Render::Window::InitInfo&) override { return nullptr; }
    Render::Window* getWindow() override { return nullptr; }
};

class TestMesh final : public Render::Mesh {
public:
    TestMesh(std::initializer_list<Box> boxes) : Render::Mesh("boxes") {
        for (const auto& box : boxes) {
            _primitiveSets.emplace_back();
            _primitiveSets.back().localBounds = box;
        }
    }

    void replaceFirstBox(const Box& box) {
        _primitiveSets.front().localBounds = box;
    }
};

class WorldBounds : public testing::Test {
protected:
    TestMesh mesh{Box{{-1, -2, -3}, {1, 2, 3}}};
    Graphics graphics{"WorldBounds", {0, 1, 0}};
    TestRenderer renderer{graphics};
    Resource::SharedPtr<Scene::Scene> scene{Builder::Scene(renderer).build()};
    Scene::Node& node{scene->getRoot()};

    void SetUp() override {
        node.attachMeshInstance(&mesh);
    }
};

TEST_F(WorldBounds, PreservesOrderAndUnknownBoundsAcrossMeshChanges) {
    const auto& original = node.getMeshInstance()->worldBounds;
    ASSERT_EQ(original.size(), 1u);
    EXPECT_EQ(original[0].getMin(), (Vec3f{-1, -2, -3}));
    EXPECT_EQ(original[0].getMax(), (Vec3f{1, 2, 3}));

    TestMesh other{Box{}, Box{Vec3f(2), Vec3f(4)}, Box{Vec3f(-8), Vec3f(-3)}};
    node.attachMeshInstance(&other);
    const auto& boxes = node.getMeshInstance()->worldBounds;
    ASSERT_EQ(boxes.size(), 3u);
    EXPECT_FALSE(boxes[0].isValid());
    EXPECT_EQ(boxes[1].getMin(), Vec3f(2));
    EXPECT_EQ(boxes[2].getMax(), Vec3f(-3));
    node.detachMeshInstance();
    EXPECT_EQ(node.getMeshInstance(), nullptr);
    node.attachMeshInstance(&mesh);
    ASSERT_EQ(node.getMeshInstance()->worldBounds.size(), 1u);
    EXPECT_EQ(node.getMeshInstance()->worldBounds[0].getMax(), (Vec3f{1, 2, 3}));
}

TEST_F(WorldBounds, InstancesShareGeometryAndMoveIndependently) {
    auto& other = *scene->createSceneNode("other");
    other.attachMeshInstance(&mesh);
    node.setPosition({10, 0, 0});
    other.setPosition({-10, 0, 0});
    const auto* a = node.getMeshInstance();
    const auto* b = other.getMeshInstance();
    ASSERT_EQ(a->mesh.get(), b->mesh.get());
    EXPECT_NE(a->worldBounds.data(), b->worldBounds.data());
    EXPECT_EQ(a->worldBounds[0].getMin(), (Vec3f{9, -2, -3}));
    EXPECT_EQ(b->worldBounds[0].getMax(), (Vec3f{-9, 2, 3}));
    other.translate({2, 0, 0});
    EXPECT_EQ(other.getMeshInstance()->worldBounds[0].getMax(), (Vec3f{-7, 2, 3}));
    EXPECT_EQ(node.getMeshInstance()->worldBounds[0].getCenter(), (Vec3f{10, 0, 0}));
    EXPECT_EQ(mesh.getPrimitiveSets()[0].localBounds.getCenter(), Vec3f(0));
}

TEST_F(WorldBounds, RotationAndNonUniformReflectionEncloseAllCorners) {
    node.setRotation(Math::Geometry::radians(45.0f), {0, 0, 1});
    auto rotated = node.getMeshInstance()->worldBounds[0];
    EXPECT_NEAR(rotated.getMax().x(), 2.12132034f, 1e-5f);
    node.scale({-2, 3, 0.5f});
    const auto& box = node.getMeshInstance()->worldBounds[0];
    Box reference;
    for (int i = 0; i < 8; ++i) {
        const Vec3f point{(i & 1) ? 1.f : -1.f, (i & 2) ? 2.f : -2.f, (i & 4) ? 3.f : -3.f};
        const auto corner = node.getTransform() * point;
        EXPECT_TRUE(box.contains(corner));
        reference.expand(corner);
    }
    EXPECT_EQ(box.getMin(), reference.getMin());
    EXPECT_EQ(box.getMax(), reference.getMax());
}

TEST_F(WorldBounds, ReparentingInvalidatesTheEntireSubtree) {
    auto& parent = *scene->createSceneNode("parent");
    auto& child = *scene->createSceneNode("child");
    auto& leaf = *scene->createSceneNode("leaf");
    node.attachChild(parent);
    parent.setPosition({20, 0, 0});
    child.attachChild(leaf);
    leaf.attachMeshInstance(&mesh);
    leaf.setPosition({1, 0, 0});
    EXPECT_EQ(leaf.getMeshInstance()->worldBounds[0].getCenter().x(), 1.f);
    parent.attachChild(child);
    EXPECT_EQ(leaf.getMeshInstance()->worldBounds[0].getCenter().x(), 21.f);
    node.translate({5, 0, 0});
    EXPECT_EQ(leaf.getAbsolutePosition().x(), 26.f);
    EXPECT_EQ(leaf.getMeshInstance()->worldBounds[0].getCenter().x(), 26.f);

    node.attachChild(child);
    EXPECT_TRUE(parent.getChildren().empty());
    EXPECT_EQ(child.getParent(), &node);
    EXPECT_EQ(leaf.getMeshInstance()->worldBounds[0].getCenter().x(), 6.f);
    child.setParent(nullptr);
    EXPECT_EQ(node.getChildren().size(), 1u);
    EXPECT_EQ(leaf.getMeshInstance()->worldBounds[0].getCenter().x(), 1.f);
}

TEST_F(WorldBounds, StaticInstancesReuseBoundsUntilInvalidated) {
    auto& camera = *scene->createSceneNode("camera");
    node.attachChild(camera);
    const auto first = node.getMeshInstance()->worldBounds.front();
    // A changed test source reveals an unexpected rescan without production counters.
    mesh.replaceFirstBox({Vec3f(-7), Vec3f(7)});
    camera.translate({3, 4, 5});
    node.attachMeshInstance(&mesh);
    node.clearDirty();
    EXPECT_EQ(node.getMeshInstance()->worldBounds[0].getMax(), first.getMax());
    node.translate({1, 0, 0});
    node.clearDirty();
    EXPECT_EQ(node.getMeshInstance()->worldBounds[0].getMax(), (Vec3f{8, 7, 7}));
}

TEST(NodeHierarchy, RejectsDuplicateChildrenAndCycles) {
    Node root("root");
    Node child("child");
    Node leaf("leaf");
    root.attachChild(child);
    root.attachChild(child);
    leaf.setParent(&child);
    leaf.attachChild(root);
    child.attachChild(child);
    EXPECT_EQ(root.getParent(), nullptr);
    EXPECT_EQ(root.getChildren().size(), 1u);
    EXPECT_EQ(child.getChildren().size(), 1u);
    EXPECT_EQ(child.getParent(), &root);
    EXPECT_TRUE(leaf.getChildren().empty());
}

} // namespace
} // Graphics
} // lug
