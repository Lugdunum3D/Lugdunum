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
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace scene = materials::scene;
using scene::spacing;
using materials::Subject;

float Application::factor(int i) {
    return static_cast<float>(i) / (side - 1);
}

// The two scales align with the sphere centers only in the front view.
void Application::drawScales() {
    auto& camera = *_camera->getCamera();
    const auto size = ImGui::GetIO().DisplaySize;
    const auto transform = camera.getProjectionMatrix() * camera.getViewMatrix();
    const auto neighbor = _rig.world({spacing, 0.f, 0.f});
    const auto right = transform * lug::Math::Vec4f{neighbor.x(), neighbor.y(), neighbor.z(), 1.f};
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

Application::Application() : lug::Core::Application{{"Materials", {0, 1, 0}}} {
    auto& window = getRenderWindowInfo().windowInitInfo;
    window.title = "Lugdunum / Materials";
    window.width = scene::width;
    window.height = scene::height;
    auto& renderer = getGraphicsInfo().rendererInitInfo;
    renderer.bloomEnabled = scene::bloomEnabled;
    renderer.antialiasing = lug::Graphics::Renderer::Antialiasing::NoAA;
    renderer.gpuProfiling = true;
}

bool Application::init(int argc, char* argv[]) {
    if (!SampleBenchmark::parsePostProcess(argc, argv, _benchmark)) {
        return false;
    }
    materials::Options options;
    if (_benchmark) {
        _benchmark->configurePostProcess(getGraphicsInfo().rendererInitInfo);
    } else if (!options.parse(argc, argv)) {
        LUG_LOG.error("Expected [--lighting=classic|workshop|garage|garage-pex] "
                      "[--subject=grid|chrome|satin|grey|blue|iron or --textured] [--msaa4x]");
        return false;
    } else if (options.msaa) {
        getGraphicsInfo().rendererInitInfo.antialiasing = lug::Graphics::Renderer::Antialiasing::MSAA4X;
    }
    _rig = options.rig;
    if (_rig.preset) {
        if (!std::ifstream{_rig.preset->environment}) {
            LUG_LOG.error("Missing {}. Run cmake -P samples/common/LightingAssets.cmake, then reconfigure and rebuild Materials.",
                          _rig.preset->environment);
            return false;
        }
        LUG_LOG.info("Materials: {} / {}", _rig.label, materials::key(options.subject));
    }
    if (!beginInit(argc, argv)) {
        return false;
    }
    auto& vulkan = static_cast<lug::Graphics::Vulkan::Renderer&>(*getGraphics().getRenderer());
    if (_benchmark) {
        _benchmark->configurePresentation(vulkan);
    }
    if (!finishInit()) {
        return false;
    }

    lug::Graphics::Builder::Scene builder{*getGraphics().getRenderer()};
    builder.setName("Materials");
    _scene = builder.build();
    if (!_scene || !createGrid() || !_iron.load(*getGraphics().getRenderer()) || !createCalibration() ||
        !createLights() || !createCamera()) {
        LUG_LOG.error("Materials: Failed to initialize the scene");
        return false;
    }

    if (_benchmark) {
        for (bool iron : {false, true}) {
            _benchmark->addPostProcessPair({iron ? "iron" : "grid", true, [this, iron] {
                setSubject(iron ? Subject::Iron : Subject::Grid);
                return true;
            }});
        }
        return _benchmark->start(vulkan, "materials");
    }

    setSubject(options.subject);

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

    return vulkan.getRenderWindow()->initGui();
}

bool Application::createGrid() {
    auto& renderer = *getGraphics().getRenderer();
    _sphere = materials::SphereMesh{}.build(renderer);
    if (!_sphere) {
        return false;
    }

    lug::Graphics::Builder::Material builder{renderer};
    builder.setBaseColorFactor({1.f, 0.f, 0.f, 1.f});
    for (int row = 0; row < side; ++row) {
        builder.setMetallicFactor(factor(row));
        for (int col = 0; col < side; ++col) {
            builder.setRoughnessFactor(factor(col));
            const int index = row * side + col;
            auto& cell = _grid[index];
            cell.material = builder.build();
            if (!cell.material) {
                return false;
            }
            cell.node = _scene->createSceneNode("sphere" + std::to_string(index));
            _scene->getRoot().attachChild(*cell.node);
            cell.node->setPosition(_rig.world({(col - side / 2) * spacing, (row - side / 2) * spacing, 0.f}));
            if (_rig.yaw != 0.f) {
                cell.node->rotate(lug::Math::Geometry::radians(_rig.yaw), {0.f, 1.f, 0.f});
            }
        }
    }
    return true;
}

bool Application::createCalibration() {
    for (size_t i = 0; i < _calibration.size(); ++i) {
        const auto& parameters = materials::calibration[i];
        lug::Graphics::Builder::Material builder{*getGraphics().getRenderer()};
        builder.setBaseColorFactor(parameters.color);
        builder.setMetallicFactor(parameters.metallic);
        builder.setRoughnessFactor(parameters.roughness);
        _calibration[i] = builder.build();
        if (!_calibration[i]) return false;
    }
    return true;
}

bool Application::createLights() {
    using namespace lug::Graphics;
    if (_rig.preset) {
        auto preset = *_rig.preset;
        preset.background = nullptr;
        preset.direction = _rig.world(preset.direction);
        lighting::Lighting maps;
        if (!maps.init(*getGraphics().getRenderer(), *_scene, preset)) return false;
        // Inactive variants have no scene node. Bind both maps before the first draw.
        for (const auto& cell : _grid) maps.apply(*cell.material);
        for (const auto& material : _calibration) maps.apply(*material);
        for (const auto& material : _iron.variants) maps.apply(*material);
        return true;
    }

    // Keep the four inverse-square point lights from the original PBR samples.
    Builder::Light builder{*getGraphics().getRenderer()};
    builder.setType(Render::Light::Type::Point);
    builder.setColor(scene::lightColor());
    builder.setConstantAttenuation(0.f);
    builder.setLinearAttenuation(0.f);
    builder.setQuadraticAttenuation(1.f);
    int index = 0;
    for (const auto& position : scene::lightPositions()) {
        auto light = builder.build();
        if (!light) {
            return false;
        }
        auto* node = _scene->createSceneNode("light" + std::to_string(index++));
        _scene->getRoot().attachChild(*node);
        node->setPosition(position);
        node->attachLight(light);
    }
    return true;
}

bool Application::createCamera() {
    lug::Graphics::Builder::Camera builder{*getGraphics().getRenderer()};
    builder.setFovY(scene::fovY);
    builder.setZNear(scene::nearPlane);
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
    views.front()->setClearColor(scene::clearColor());
    return true;
}

void Application::setSubject(Subject subject) {
    _subject = subject;
    // Keep all materials alive. Only the center instance is needed for a close-up.
    for (size_t i = 0; i < _grid.size(); ++i) {
        auto& cell = _grid[i];
        if (subject == Subject::Grid) {
            cell.node->attachMeshInstance(_sphere, cell.material);
        } else if (i != centerIndex) {
            cell.node->detachMeshInstance();
        } else if (subject == Subject::Iron) {
            cell.node->attachMeshInstance(_sphere, _iron.variants[_maps]);
        } else {
            cell.node->attachMeshInstance(_sphere, _calibration[static_cast<size_t>(subject)]);
        }
    }
    resetCamera();
    _overlay.reset();
}

void Application::setIronMaps(unsigned maps) {
    _maps = maps & materials::RustedIron::All;
    if (_subject == Subject::Iron) {
        _grid[centerIndex].node->attachMeshInstance(_sphere, _iron.variants[_maps]);
    }
}

void Application::frameSubject() {
    using Space = lug::Graphics::Node::TransformSpace;
    const auto& viewport = getWindow()->getRenderViews().front()->getViewport();
    const float aspect = viewport.extent.width > 0 && viewport.extent.height > 0 ? viewport.getRatio() : 1.f;
    const auto position = _rig.world(scene::eye(_subject != Subject::Grid, _orbit, aspect));
    // In a narrow portrait window the camera can move beyond the usual far plane.
    const float farPlane = std::max(100.f, position.length() + 25.f);
    auto& camera = *_camera->getCamera();
    if (camera.getZFar() != farPlane) {
        camera.setZFar(farPlane);
    }
    _camera->setPosition(position, Space::Parent);
    camera.lookAt({0.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, Space::World);
}

void Application::resetCamera() {
    _autoOrbit = false;
    _orbit = {};
    frameSubject();
    _homeView = _camera->getCamera()->getViewMatrix();
}

void Application::onEvent(const lug::Window::Event& event) {
    if (event.type == lug::Window::Event::Type::Close) {
        close();
    }
}

void Application::onFrame(const lug::System::Time& elapsedTime) {
    if (_benchmark) {
        if (!_benchmark->tick(getGraphics().getRenderer()->getRenderStats(), elapsedTime.getMilliseconds<double>())) {
            close();
        }
        return;
    }
    const auto& stats = getGraphics().getRenderer()->getRenderStats();
    if (stats.frame.frameNumber == 1) {
        LUG_LOG.info("Materials: first frame, {} scene draws, {} triangles",
                     stats.frame.sceneDrawCalls, stats.frame.triangles);
    }
    _overlay.record(stats);
    const auto before = _camera->getCamera()->getViewMatrix();
    _cameraMover.onFrame(elapsedTime);
    // Manual navigation takes over at the current orbit position.
    _autoOrbit = _autoOrbit && (_camera->getCamera()->getViewMatrix() == before);
    if (_autoOrbit) {
        _orbit.advance(elapsedTime.getSeconds<float>());
        frameSubject();
    }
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

void Application::drawSphereControls() {
    using Iron = materials::RustedIron;
    const ImVec4 accent{0.29f, 0.86f, 0.76f, 1.f};
    if (_subject == Subject::Iron) {
        ImGui::TextColored(accent, "Rusted iron   /   2048 x 2048");
        auto maps = _maps;
        ImGui::CheckboxFlags("Base color", &maps, Iron::BaseColor);
        ImGui::CheckboxFlags("Metallic / roughness", &maps, Iron::MetallicRoughness);
        ImGui::CheckboxFlags("Normal map", &maps, Iron::Normal);
        if (maps != _maps) setIronMaps(maps);
    } else {
        const auto& p = materials::calibration[static_cast<size_t>(_subject)];
        ImGui::TextColored(accent, "%s", p.label);
        ImGui::TextDisabled("Metal %.2f   Roughness %.2f", p.metallic, std::max(p.roughness, 0.05f));
    }

    ImGui::Separator();
    ImGui::Checkbox("Auto orbit", &_autoOrbit);
    ImGui::SameLine();
    if (ImGui::Button("Reset camera")) {
        resetCamera();
    }
    ImGui::PushItemWidth(153.f);
    ImGui::SliderFloat("Speed", &_orbit.speed, 1.f, 60.f, "%.1f deg/s", ImGuiSliderFlags_AlwaysClamp);
    bool changed = ImGui::SliderFloat("Distance", &_orbit.distance, 1.5f, 8.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    changed |= ImGui::SliderFloat("Elevation", &_orbit.elevation, -85.f, 85.f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::SliderFloat("Azimuth", &_orbit.azimuth, 0.f, 360.f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp)) {
        _autoOrbit = false;
        changed = true;
    }
    ImGui::PopItemWidth();
    if (changed) {
        frameSubject();
    }
}

void Application::drawOverlay() {
    const auto size = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({12.f, 12.f}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints({276.f, 0.f}, {276.f, std::max(80.f, size.y - 24.f)});
    ImGui::SetNextWindowBgAlpha(0.92f);
    if (ImGui::Begin("Lugdunum  /  Materials", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (ImGui::RadioButton("Grid", _subject == Subject::Grid) && _subject != Subject::Grid) {
            setSubject(Subject::Grid);
        }
        ImGui::SameLine();
        if (ImGui::RadioButton("Textured sphere", _subject == Subject::Iron) && _subject != Subject::Iron) {
            setSubject(Subject::Iron);
        }
        ImGui::Separator();
        if (_subject != Subject::Grid) {
            drawSphereControls();
        } else {
            ImGui::TextColored({0.29f, 0.86f, 0.76f, 1.f}, "Material grid   /   %d x %d", side, side);
            ImGui::TextDisabled("Roughness   0.00 -> 0.05 in shader");
        }
        auto& renderer = *getGraphics().getRenderer();
        bool bloom = renderer.isBloomEnabled();
        if (ImGui::Checkbox("Bloom", &bloom)) {
            renderer.isBloomEnabled(bloom);
        }
        ImGui::SameLine();
        ImGui::TextDisabled("MSAA %ux", 1u << static_cast<unsigned>(renderer.getAntialiasing()));
        ImGui::TextDisabled("%s", _rig.label);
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
    if (_subject == Subject::Grid && _camera->getCamera()->getViewMatrix() == _homeView) {
        drawScales();
    }
}
