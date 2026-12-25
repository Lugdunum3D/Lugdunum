#include "Application.hpp"

#include <algorithm>
#include <fstream>
#include <string>
#include <imgui.h>
#include <lug/Graphics/Builder/Camera.hpp>
#include <lug/Graphics/Builder/Light.hpp>
#include <lug/Graphics/Renderer.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/System/Logger/Logger.hpp>

Application::Application() : lug::Core::Application{{"Sponza", {0, 1, 0}}} {
    auto& window = getRenderWindowInfo().windowInitInfo;
    window.title = "Lugdunum / Sponza";
    window.width = 1280;
    window.height = 720;

    auto& renderer = getGraphicsInfo().rendererInitInfo;
    renderer.antialiasing = lug::Graphics::Renderer::Antialiasing::NoAA;
    renderer.bloomEnabled = false;
}

bool Application::init(int argc, char* argv[]) {
    if (!lug::Core::Application::init(argc, argv)) {
        return false;
    }

    if (argc > 1 && std::string(argv[1]) == "--bounds") {
        _bounds.toggle();
    }
    _cameraMover.setEventSource(*getWindow(), getInput());
    auto& actions = getInput().getActionMap();
    _resetCamera = actions.registerAction("Camera.Reset");
    _toggleGui = actions.registerAction("Debug.ToggleGui");
    _toggleBounds = actions.registerAction("Debug.ToggleBounds");
    if (!actions.loadFromFile("config/sponza.ini")) {
        return false;
    }
    const char* local = "config/sponza.local.ini";
    if (std::ifstream{local}) {
        actions.loadOverridesFromFile(local);
    }

    if (!initScene()) {
        LUG_LOG.error("Sponza: failed to initialize the atrium");
        return false;
    }
    return static_cast<lug::Graphics::Vulkan::Render::Window*>(getWindow())->initGui();
}

bool Application::initScene() {
    using namespace lug::Graphics;
    auto& renderer = *_graphics.getRenderer();
    _scene = Resource::SharedPtr<Scene::Scene>::cast(
        renderer.getResourceManager()->loadFile("models/Sponza/Sponza.gltf"));
    if (!_scene) {
        LUG_LOG.error("Sponza: check models/Sponza/Sponza.gltf and its external resources");
        return false;
    }

    Builder::Camera cameraBuilder(renderer);
    cameraBuilder.setFovY(65.0f);
    cameraBuilder.setZNear(0.05f);
    cameraBuilder.setZFar(100.0f);
    auto camera = cameraBuilder.build();
    auto& views = getWindow()->getRenderViews();
    if (!camera || views.empty()) {
        return false;
    }

    // Keep the camera and lights outside the scaled model node.
    _camera = _scene->createSceneNode("camera");
    _scene->getRoot().attachChild(*_camera);
    _camera->attachCamera(camera);
    _cameraMover.setTargetNode(*_camera);
    resetCamera();
    views.front()->attachCamera(camera);
    views.front()->setClearColor({0.36f, 0.60f, 0.92f});

    Builder::Light lightBuilder(renderer);
    lightBuilder.setType(Render::Light::Type::Ambient);
    lightBuilder.setColor({0.30f, 0.34f, 0.42f, 1.0f});
    auto ambient = lightBuilder.build();
    lightBuilder.setType(Render::Light::Type::Directional);
    lightBuilder.setColor({2.8f, 2.45f, 2.1f, 1.0f});
    lightBuilder.setDirection({-0.45f, -1.0f, 0.55f});
    auto sun = lightBuilder.build();
    if (!ambient || !sun) {
        return false;
    }
    _scene->getRoot().attachLight(ambient);
    auto* sunNode = _scene->createSceneNode("sun");
    _scene->getRoot().attachChild(*sunNode);
    sunNode->attachLight(sun);
    return true;
}

void Application::resetCamera() {
    using Space = lug::Graphics::Node::TransformSpace;
    _camera->setPosition({8.5f, 1.55f, -0.3f}, Space::Parent);
    _camera->getCamera()->lookAt({-5.0f, 2.75f, -0.3f}, {0.0f, 1.0f, 0.0f}, Space::World);
}

void Application::onEvent(const lug::Window::Event& event) {
    if (event.type == lug::Window::Event::Type::Close) {
        close();
    }
}

void Application::onFrame(const lug::System::Time& elapsedTime) {
    const auto& stats = _graphics.getRenderer()->getRenderStats();
    if (stats.frame.frameNumber == 1) {
        LUG_LOG.info("Sponza: first frame, {} scene draws, {} triangles",
                     stats.frame.sceneDrawCalls, stats.frame.triangles);
    }
    _overlay.record(stats);

    const auto& input = getInput();
    if (input.wasPressed(_toggleBounds)) {
        _bounds.toggle();
    }
    if (input.wasPressed(_toggleGui)) {
        _showGui = !_showGui;
    }
    _cameraMover.onFrame(elapsedTime);
    if (input.wasPressed(_resetCamera)) {
        resetCamera();
    }
    if (_showGui) {
        drawOverlay();
    }
    _bounds.draw(_scene->getRoot(), *getWindow()->getRenderViews().front());
}

void Application::drawOverlay() {
    const auto size = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({12.0f, 12.0f}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints({280.0f, 0.0f}, {280.0f, std::max(80.0f, size.y - 24.0f)});
    ImGui::SetNextWindowBgAlpha(0.92f);
    if (ImGui::Begin("Lugdunum  /  Sponza", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextDisabled("Vulkan   %.0f x %.0f", size.x, size.y);
        auto& view = *getWindow()->getRenderViews().front();
        _overlay.draw(view);
        _bounds.drawControls(view);
        if (ImGui::CollapsingHeader("Controls")) {
            ImGui::TextDisabled("Default bindings");
            ImGui::TextUnformatted("Arrows          Move camera\n"
                                   "Space / LShift  Up / down\n"
                                   "C / LAlt        Capture / release\n"
                                   "Home            Reset camera\n"
                                   "F3              Toggle overlay\n"
                                   "F4              Toggle bounds");
        }
    }
    ImGui::End();
}
