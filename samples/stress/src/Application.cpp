#include "Application.hpp"

#include <array>
#include <cmath>
#include <fstream>
#include <string>
#include <lug/Graphics/Builder/Camera.hpp>
#include <lug/Graphics/Builder/Light.hpp>
#include <lug/Graphics/Builder/SkyBox.hpp>
#include <lug/Graphics/Renderer.hpp>
#include <lug/Math/Geometry/Trigonometry.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace {
constexpr std::array<std::size_t, 6> gridSizes{{1, 4, 8, 10, 20, 32}};
constexpr float spacing = 2.25f;
constexpr float fovY = 45.0f;
using Space = lug::Graphics::Node::TransformSpace;
} // namespace

Application::Application() : lug::Core::Application{{"stress", {0, 1, 0}}} {
    auto& window = getRenderWindowInfo().windowInitInfo;
    window.title = "Lugdunum / Stress";
    window.width = 960;
    window.height = 720;
    getGraphicsInfo().rendererInitInfo.displayMode = lug::Graphics::Renderer::DisplayMode::Full;
    getGraphicsInfo().rendererInitInfo.antialiasing = lug::Graphics::Renderer::Antialiasing::MSAA4X;
}

bool Application::init(int argc, char* argv[]) {
    if (!lug::Core::Application::init(argc, argv)) {
        return false;
    }

    _cameraMover.setEventSource(*getWindow(), getInput());
    auto& actions = getInput().getActionMap();
    _smallerGrid = actions.registerAction("Stress.SmallerGrid");
    _largerGrid = actions.registerAction("Stress.LargerGrid");
    _resetCamera = actions.registerAction("Stress.ResetCamera");
    _toggleBloom = actions.registerAction("Renderer.ToggleBloom");
    if (!actions.loadFromFile("config/stress.ini")) {
        return false;
    }
    const char* local = "config/stress.local.ini";
    if (std::ifstream{local}) {
        actions.loadOverridesFromFile(local);
    }

    if (!initScene()) {
        LUG_LOG.error("Stress: failed to initialize the scene");
        return false;
    }
    updateGrid();
    return true;
}

bool Application::initScene() {
    using namespace lug::Graphics;
    auto& renderer = *_graphics.getRenderer();
    _scene = Resource::SharedPtr<Scene::Scene>::cast(
        renderer.getResourceManager()->loadFile("models/DamagedHelmet/DamagedHelmet.gltf"));
    if (!_scene) {
        return false;
    }

    // Keep the imported helmet as the first cell, under the same correction as in Hello.
    _grid = _scene->getSceneNode("UnityGlTF_correctionMatrix");
    if (!_grid || _grid->getChildren().empty()) {
        return false;
    }
    auto* helmet = static_cast<Scene::Node*>(_grid->getChildren().front());
    const auto* instance = helmet->getMeshInstance();
    if (!instance || instance->materials.empty()) {
        return false;
    }
    _helmets.push_back(helmet);
    _grid->rotate(lug::Math::Geometry::radians(270.0f), {0.0f, 1.0f, 0.0f}, Space::World);

    Builder::Camera cameraBuilder(renderer);
    cameraBuilder.setFovY(fovY);
    cameraBuilder.setZNear(0.1f);
    cameraBuilder.setZFar(250.0f);
    auto camera = cameraBuilder.build();
    auto& views = getWindow()->getRenderViews();
    if (!camera || views.empty()) {
        return false;
    }
    _camera = _scene->createSceneNode("camera");
    _scene->getRoot().attachChild(*_camera);
    _camera->attachCamera(camera);
    _cameraMover.setTargetNode(*_camera);
    views.front()->attachCamera(camera);

    Builder::Light lightBuilder(renderer);
    lightBuilder.setType(Render::Light::Type::Ambient);
    lightBuilder.setColor({0.01f, 0.01f, 0.01f});
    auto ambient = lightBuilder.build();
    lightBuilder.setType(Render::Light::Type::Directional);
    lightBuilder.setColor({2.0f, 2.0f, 2.0f});
    lightBuilder.setDirection({-5.0f, -5.0f, -5.0f});
    auto sun = lightBuilder.build();
    if (!ambient || !sun) {
        return false;
    }
    _scene->getRoot().attachLight(ambient);
    auto* light = _scene->createSceneNode("sun");
    _scene->getRoot().attachChild(*light);
    light->attachLight(sun);

    Builder::SkyBox skyBuilder(renderer);
    skyBuilder.setMagFilter(Render::Texture::Filter::Linear);
    skyBuilder.setMinFilter(Render::Texture::Filter::Linear);
    skyBuilder.setBackgroundFilename("textures/Road_to_MonumentValley/Background.jpg");
    skyBuilder.setEnvironnementFilename("textures/Road_to_MonumentValley/Environnement.hdr");
    auto sky = skyBuilder.build();
    if (!sky) {
        return false;
    }
    auto irradiance = sky->createIrradianceMap(renderer);
    auto prefiltered = sky->createPrefilteredMap(renderer);
    if (!irradiance || !prefiltered) {
        return false;
    }
    _scene->setSkyBox(sky);
    for (const auto& material : instance->materials) {
        material->setIrradianceMap(irradiance);
        material->setPrefilteredMap(prefiltered);
    }
    return true;
}

void Application::updateGrid() {
    const auto side = gridSizes[_preset];
    const auto count = side * side;
    const auto mesh = _helmets.front()->getMeshInstance()->mesh;

    // Scene owns the nodes. Reuse them as the grid shrinks and grows.
    while (_helmets.size() < count) {
        auto* node = _scene->createSceneNode("helmet_" + std::to_string(_helmets.size()));
        _grid->attachChild(*node);
        _helmets.push_back(node);
    }

    const float center = static_cast<float>(side - 1) * 0.5f;
    for (std::size_t i = 0; i < _helmets.size(); ++i) {
        auto& node = *_helmets[i];
        if (i >= count) {
            node.detachMeshInstance();
            continue;
        }
        if (!node.getMeshInstance()) {
            node.attachMeshInstance(mesh);
        }
        const float x = static_cast<float>(i % side) - center;
        const float y = center - static_cast<float>(i / side);
        node.setPosition({x * spacing, y * spacing, 0.0f}, Space::Parent);
    }

    resetCamera();
    LUG_LOG.info("Stress: {} x {} grid, {} helmets, shared mesh and material", side, side, count);
}

void Application::resetCamera() {
    // Fit the grid vertically and leave room for the front of the helmets.
    const float halfHeight = spacing * static_cast<float>(gridSizes[_preset]) * 0.5f;
    const float distance = 1.5f + halfHeight / std::tan(lug::Math::Geometry::radians(fovY * 0.5f));
    _camera->setPosition({distance, 0.0f, 0.0f}, Space::Parent);
    _camera->getCamera()->lookAt({0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, Space::World);
}

void Application::onEvent(const lug::Window::Event& event) {
    if (event.type == lug::Window::Event::Type::Close) {
        close();
    }
}

void Application::onFrame(const lug::System::Time& elapsedTime) {
    const auto& input = getInput();
    if (input.wasPressed(_toggleBloom)) {
        auto* renderer = _graphics.getRenderer();
        renderer->isBloomEnabled(!renderer->isBloomEnabled());
    }
    if (input.wasPressed(_largerGrid) && _preset + 1 < gridSizes.size()) {
        ++_preset;
        updateGrid();
    } else if (input.wasPressed(_smallerGrid) && _preset > 0) {
        --_preset;
        updateGrid();
    } else if (input.wasPressed(_resetCamera)) {
        resetCamera();
    }
    _cameraMover.onFrame(elapsedTime);
}
