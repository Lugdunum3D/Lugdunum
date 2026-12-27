#include "Application.hpp"

#include <array>
#include <cstdint>
#include <lug/Graphics/Builder/Camera.hpp>
#include <lug/Graphics/Builder/Light.hpp>
#include <lug/Graphics/Builder/Material.hpp>
#include <lug/Graphics/Builder/Mesh.hpp>
#include <lug/Graphics/Builder/Scene.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace Builder = lug::Graphics::Builder;
namespace Render = lug::Graphics::Render;

Application::Application() : lug::Core::Application{{"Triangle", {0, 1, 0}}} {
    getRenderWindowInfo().windowInitInfo.title = "Lugdunum / Triangle";
    getGraphicsInfo().rendererInitInfo.bloomEnabled = false;
}

bool Application::init(int argc, char* argv[]) {
    if (!lug::Core::Application::init(argc, argv)) {
        return false;
    }

    return createScene() && createTriangle() && createCamera() && createLight();
}

bool Application::createScene() {
    Builder::Scene builder{*getGraphics().getRenderer()};
    builder.setName("scene");
    _scene = builder.build();
    if (!_scene) {
        LUG_LOG.error("Triangle: Failed to create the scene");
        return false;
    }
    return true;
}

bool Application::createTriangle() {
    // Each index selects a position, a normal and a color from the same row.
    const std::array<lug::Math::Vec3f, 3> positions{{
        {-1.0f, -1.0f, 0.0f},
        { 1.0f, -1.0f, 0.0f},
        { 0.0f,  1.0f, 0.0f}
    }};
    const std::array<lug::Math::Vec3f, 3> normals{{
        {0.0f, 0.0f, 1.0f},
        {0.0f, 0.0f, 1.0f},
        {0.0f, 0.0f, 1.0f}
    }};
    const std::array<lug::Math::Vec4f, 3> colors{{
        {0.0f, 0.0f, 1.0f, 1.0f}, // Bottom left
        {0.0f, 1.0f, 0.0f, 1.0f}, // Bottom right
        {1.0f, 0.0f, 0.0f, 1.0f}  // Top
    }};
    const std::array<uint16_t, 3> indices{{0, 1, 2}};

    auto& renderer = *getGraphics().getRenderer();
    Builder::Mesh builder{renderer};
    builder.setName("triangle");
    auto* primitive = builder.addPrimitiveSet();
    primitive->setMode(Render::Mesh::PrimitiveSet::Mode::Triangles);

    using Attribute = Render::Mesh::PrimitiveSet::Attribute::Type;
    const auto addBuffer = [primitive](Attribute type, const auto& values) {
        primitive->addAttributeBuffer(values.data(), sizeof(values[0]), static_cast<uint32_t>(values.size()), type);
    };
    addBuffer(Attribute::Indice, indices);
    addBuffer(Attribute::Position, positions);
    addBuffer(Attribute::Normal, normals);
    addBuffer(Attribute::Color, colors);

    auto mesh = builder.build();
    auto material = Builder::Material{renderer}.build();
    if (!mesh || !material) {
        LUG_LOG.error("Triangle: Failed to create the mesh or material");
        return false;
    }

    auto* node = _scene->createSceneNode("triangle");
    _scene->getRoot().attachChild(*node);
    node->attachMeshInstance(mesh, material);
    return true;
}

bool Application::createCamera() {
    Builder::Camera builder{*getGraphics().getRenderer()};
    builder.setFovY(45.0f);
    builder.setZNear(0.1f);
    builder.setZFar(100.0f);

    auto camera = builder.build();
    auto& views = getWindow()->getRenderViews();
    if (!camera || views.empty()) {
        LUG_LOG.error("Triangle: Missing camera or render view");
        return false;
    }

    auto* node = _scene->createSceneNode("camera");
    _scene->getRoot().attachChild(*node);
    node->attachCamera(camera);

    using Space = lug::Graphics::Node::TransformSpace;
    node->setPosition({0.0f, 0.0f, 4.0f}, Space::World);
    camera->lookAt({0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, Space::World);
    views.front()->attachCamera(camera);
    return true;
}

bool Application::createLight() {
    // White ambient light preserves the interpolated vertex colors.
    Builder::Light builder{*getGraphics().getRenderer()};
    builder.setType(Render::Light::Type::Ambient);
    builder.setColor({1.0f, 1.0f, 1.0f, 1.0f});

    auto light = builder.build();
    if (!light) {
        LUG_LOG.error("Triangle: Failed to create the ambient light");
        return false;
    }

    _scene->getRoot().attachLight(light);
    return true;
}

void Application::onEvent(const lug::Window::Event& event) {
    if (event.type == lug::Window::Event::Type::Close) {
        close();
    }
}
