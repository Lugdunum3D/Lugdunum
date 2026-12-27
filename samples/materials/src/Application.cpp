#include "Application.hpp"
#include "SphereMesh.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <string>
#include <imgui.h>
#include <lug/Graphics/Builder/Camera.hpp>
#include <lug/Graphics/Builder/Light.hpp>
#include <lug/Graphics/Builder/Material.hpp>
#include <lug/Graphics/Builder/Scene.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace {
constexpr int side = 7;
constexpr float spacing = 2.5f;

float coordinate(int i) {
    return (i - side / 2) * spacing;
}

float factor(int i) {
    return static_cast<float>(i) / (side - 1);
}

// The two scales align with the sphere centers only in the front view.
void drawScales(lug::Graphics::Render::Camera::Camera& camera) {
    const auto size = ImGui::GetIO().DisplaySize;
    const auto transform = camera.getProjectionMatrix() * camera.getViewMatrix();
    const auto right = transform * lug::Math::Vec4f{spacing, 0.f, 0.f, 1.f};
    const float step = 0.5f * size.x * right.x() / right.w();
    const float edge = (side * 0.5f) * step;
    if (step < 44.f || edge + 48.f > size.y * 0.5f || edge + 100.f > size.x * 0.5f) {
        return;
    }

    auto* list = ImGui::GetBackgroundDrawList();
    const ImU32 accent = IM_COL32(74, 219, 194, 255);
    const ImU32 text = IM_COL32(215, 223, 235, 255);
    const auto label = [list](float x, float y, ImU32 color, const char* value) {
        const auto extent = ImGui::CalcTextSize(value);
        list->AddText({x - extent.x * 0.5f, y - extent.y * 0.5f}, color, value);
    };
    const ImVec2 center{size.x * 0.5f, size.y * 0.5f};
    const float column = center.x + edge + 46.f;
    const float row = center.y + edge + 12.f;
    label(center.x, row + 21.f, accent, "ROUGHNESS");
    label(column, center.y - edge - 12.f, accent, "METALLIC");
    for (int i = 0; i < side; ++i) {
        char value[12];
        std::snprintf(value, sizeof(value), "%.2f", factor(i));
        const float offset = (i - side / 2) * step;
        label(center.x + offset, row, text, value);
        label(column, center.y - offset, text, value);
    }
}
} // namespace

Application::Application() : lug::Core::Application{{"Materials", {0, 1, 0}}} {
    auto& window = getRenderWindowInfo().windowInitInfo;
    window.title = "Lugdunum / Materials";
    window.width = 1280;
    window.height = 720;
    auto& renderer = getGraphicsInfo().rendererInitInfo;
    renderer.bloomEnabled = false;
    renderer.gpuProfiling = true;
}

bool Application::init(int argc, char* argv[]) {
    if (!lug::Core::Application::init(argc, argv)) {
        return false;
    }

    lug::Graphics::Builder::Scene builder{*getGraphics().getRenderer()};
    builder.setName("Material grid");
    _scene = builder.build();
    if (!_scene || !createGrid() || !createLights() || !createCamera()) {
        LUG_LOG.error("Materials: Failed to initialize the scene");
        return false;
    }

    _cameraMover.setEventSource(*getWindow(), getInput());
    auto& actions = getInput().getActionMap();
    _resetCamera = actions.registerAction("Camera.Reset");
    _toggleGui = actions.registerAction("Debug.ToggleGui");
    if (!actions.loadFromFile("config/materials.ini")) {
        return false;
    }
    const char* local = "config/materials.local.ini";
    if (std::ifstream{local}) {
        actions.loadOverridesFromFile(local);
    }

    return static_cast<lug::Graphics::Vulkan::Render::Window*>(getWindow())->initGui();
}

bool Application::createGrid() {
    auto& renderer = *getGraphics().getRenderer();
    auto sphere = materials::SphereMesh{}.build(renderer);
    if (!sphere) {
        return false;
    }

    lug::Graphics::Builder::Material builder{renderer};
    builder.setBaseColorFactor({1.f, 0.f, 0.f, 1.f});
    for (int row = 0; row < side; ++row) {
        builder.setMetallicFactor(factor(row));
        for (int col = 0; col < side; ++col) {
            builder.setRoughnessFactor(factor(col));
            auto material = builder.build();
            if (!material) {
                return false;
            }
            auto* node = _scene->createSceneNode("sphere" + std::to_string(row * side + col));
            _scene->getRoot().attachChild(*node);
            node->setPosition({coordinate(col), coordinate(row), 0.f});
            node->attachMeshInstance(sphere, material);
        }
    }
    return true;
}

bool Application::createLights() {
    using namespace lug::Graphics;
    // Keep the four inverse-square point lights from the original PBR samples.
    Builder::Light builder{*getGraphics().getRenderer()};
    builder.setType(Render::Light::Type::Point);
    builder.setColor({300.f, 300.f, 300.f, 1.f});
    builder.setLinearAttenuation(0.f);
    int index = 0;
    for (float x : {-10.f, 10.f}) {
        for (float y : {-10.f, 10.f}) {
            auto light = builder.build();
            if (!light) {
                return false;
            }
            auto* node = _scene->createSceneNode("light" + std::to_string(index++));
            _scene->getRoot().attachChild(*node);
            node->setPosition({x, y, 10.f});
            node->attachLight(light);
        }
    }
    return true;
}

bool Application::createCamera() {
    lug::Graphics::Builder::Camera builder{*getGraphics().getRenderer()};
    builder.setFovY(45.f);
    builder.setZNear(0.1f);
    auto camera = builder.build();
    auto& views = getWindow()->getRenderViews();
    if (!camera || views.empty()) {
        return false;
    }

    _camera = _scene->createSceneNode("camera");
    _scene->getRoot().attachChild(*_camera);
    _camera->attachCamera(camera);
    _cameraMover.setTargetNode(*_camera);
    views.front()->attachCamera(camera);
    views.front()->setClearColor({0.012f, 0.016f, 0.024f});
    resetCamera();
    return true;
}

void Application::resetCamera() {
    using Space = lug::Graphics::Node::TransformSpace;
    const float aspect = getWindow()->getRenderViews().front()->getViewport().getRatio();
    const float distance = 25.f / std::min(1.f, aspect);
    // In a narrow portrait window the camera can move beyond the usual far plane.
    _camera->getCamera()->setZFar(std::max(100.f, distance + 25.f));
    _camera->setPosition({0.f, 0.f, distance}, Space::Parent);
    _camera->getCamera()->lookAt({0.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, Space::World);
    _homeView = _camera->getCamera()->getViewMatrix();
}

void Application::onEvent(const lug::Window::Event& event) {
    if (event.type == lug::Window::Event::Type::Close) {
        close();
    }
}

void Application::onFrame(const lug::System::Time& elapsedTime) {
    const auto& stats = getGraphics().getRenderer()->getRenderStats();
    if (stats.frame.frameNumber == 1) {
        LUG_LOG.info("Materials: first frame, {} scene draws, {} triangles",
                     stats.frame.sceneDrawCalls, stats.frame.triangles);
    }
    _overlay.record(stats);
    _cameraMover.onFrame(elapsedTime);
    if (getInput().wasPressed(_resetCamera)) {
        resetCamera();
    }
    if (getInput().wasPressed(_toggleGui)) {
        _showGui = !_showGui;
    }
    if (_showGui) {
        drawOverlay();
    }
}

void Application::drawOverlay() {
    auto& camera = *_camera->getCamera();
    if (camera.getViewMatrix() == _homeView) {
        drawScales(camera);
    }

    const auto size = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({12.f, 12.f}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints({276.f, 0.f}, {276.f, std::max(80.f, size.y - 24.f)});
    ImGui::SetNextWindowBgAlpha(0.92f);
    if (ImGui::Begin("Lugdunum  /  Materials", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextColored({0.29f, 0.86f, 0.76f, 1.f}, "Material grid   /   %d x %d", side, side);
        ImGui::TextDisabled("Classic   /   4 point lights");
        ImGui::TextDisabled("Roughness   0.00 -> 0.05 in shader");
        ImGui::TextDisabled("Home  Reset view    F3  Hide UI");
        if (ImGui::CollapsingHeader("Controls")) {
            ImGui::TextUnformatted("Default bindings\n"
                                   "Arrows          Move camera\n"
                                   "Space / LShift  Up / down\n"
                                   "C / LAlt        Capture / release");
        }
        _overlay.draw(*getWindow()->getRenderViews().front());
    }
    ImGui::End();
}
