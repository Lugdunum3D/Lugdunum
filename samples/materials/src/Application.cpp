#include "Application.hpp"
#include "../../common/Upscaling.hpp"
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
    const auto neighbor = rig().world({spacing, 0.f, 0.f});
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
    bool fullHD = false;
    if (!samples::parseDisplayOptions(argc, argv, getGraphicsInfo().rendererInitInfo, fullHD)) return false;
    if (!SampleBenchmark::parsePostProcess(argc, argv, _benchmark)) {
        return false;
    }
    materials::Options options;
    if (_benchmark) {
        _benchmark->configurePostProcess(getGraphicsInfo().rendererInitInfo);
    } else if (!options.parse(argc, argv)) {
        LUG_LOG.error("Expected [--1080p] [--lighting=classic|workshop|garage|garage-pex] "
                      "[--subject=grid|chrome|satin|grey|blue|iron or --textured] [--msaa4x | --bilinear | --fsr-quality]");
        return false;
    } else if (options.msaa) {
        getGraphicsInfo().rendererInitInfo.antialiasing = lug::Graphics::Renderer::Antialiasing::MSAA4X;
    }
    if (fullHD) {
        samples::setBorderlessResolution(getRenderWindowInfo().windowInitInfo, fullHD);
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
        !createLights()) {
        LUG_LOG.error("Materials: Failed to initialize the scene");
        return false;
    }
    if (!setLighting(materials::LightingSettings{options.rig})) {
        // The optional HDR bundle must never prevent interactive use.
        LUG_LOG.warn("Materials: {} Using Classic.", _lightingError);
    }
    if (!createCamera()) {
        LUG_LOG.error("Materials: Failed to initialize the camera");
        return false;
    }
    LUG_LOG.info("Materials: {} / {}", rig().label, materials::key(options.subject));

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
    _quit = actions.registerAction("Application.Quit");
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
        }
    }
    positionGrid();
    return true;
}

void Application::positionGrid() {
    for (int i = 0; i < side * side; ++i) {
        auto& node = *_grid[i].node;
        const auto position = rig().world({(i % side - side / 2) * spacing, (i / side - side / 2) * spacing, 0.f});
        node.setPosition(position, lug::Graphics::Node::TransformSpace::Parent);
        node.setRotation(lug::Math::Geometry::radians(rig().yaw), {0.f, 1.f, 0.f});
    }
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
    Builder::Light builder{*getGraphics().getRenderer()};
    builder.setType(Render::Light::Type::Directional);
    const float energy = lighting::garageDirectional.directional;
    builder.setColor({energy, energy, energy, 1.f});
    _sun = builder.build();
    if (!_sun) return false;

    builder.setType(Render::Light::Type::Point);
    builder.setColor(scene::lightColor());
    builder.setConstantAttenuation(0.f);
    builder.setLinearAttenuation(0.f);
    builder.setQuadraticAttenuation(1.f);
    const auto positions = scene::lightPositions();
    for (size_t i = 0; i < _points.size(); ++i) {
        auto& point = _points[i];
        point.light = builder.build();
        if (!point.light) return false;
        point.node = _scene->createSceneNode("light" + std::to_string(i));
        _scene->getRoot().attachChild(*point.node);
        point.node->setPosition(positions[i]);
        point.node->attachLight(point.light);
    }
    return true;
}

bool Application::setLighting(const materials::LightingSettings& settings) {
    const auto* preset = settings.rig.preset;
    lighting::Lighting maps;
    if (preset) {
        // Do not modify the live scene until both maps are ready. Garage and
        // Garage PEX use one cache entry, including when one component is off.
        auto found = _environments.find(preset->environment);
        if (found == _environments.end()) {
            // Generating the maps is synchronous. Do not advance the camera by
            // the load time on the next frame (the startup clock starts later).
            _skipCameraStep = _camera != nullptr;
            if (!std::ifstream{preset->environment} ||
                !maps.loadEnvironment(*getGraphics().getRenderer(), preset->environment)) {
                _lightingError = std::string{"Cannot load "} + preset->environment + ".";
                return false;
            }
            _environments.emplace(preset->environment, maps);
        } else {
            maps = found->second;
        }
    }

    const auto previous = rig();
    _lighting = preset ? settings : materials::LightingSettings{};
    _lightingError.clear();
    if (previous.yaw != rig().yaw) changeOrientation(previous);
    for (const auto& point : _points) {
        point.node->attachLight(preset ? nullptr : point.light);
    }
    if (_lighting.directional) {
        _sun->setDirection(rig().world(lighting::garageDirectional.direction));
    }
    _scene->getRoot().attachLight(preset && _lighting.directional ? _sun : nullptr);

    // Inactive materials must also be ready when the next subject is selected.
    const auto apply = [&](auto& material) { maps.apply(*material, _lighting.diffuse, _lighting.specular); };
    for (const auto& cell : _grid) apply(cell.material);
    for (const auto& material : _calibration) apply(material);
    for (const auto& material : _iron.variants) apply(material);
    _overlay.reset();
    return true;
}

void Application::changeOrientation(const materials::Rig& previous) {
    positionGrid();
    if (!_camera) return; // Startup, before the first subject is framed.

    auto& camera = *_camera->getCamera();
    if (camera.getViewMatrix() == _framedView || _autoOrbit) {
        // Rebuild the current framing to avoid drift over repeated switches.
        frameSubject();
    } else {
        // Free movement may no longer be looking at the center of the grid.
        using Space = lug::Graphics::Node::TransformSpace;
        const auto local = previous.local(_camera->getAbsolutePosition());
        _camera->setPosition(rig().world(local), Space::Parent);
        _camera->rotate(lug::Math::Geometry::radians(rig().yaw - previous.yaw), {0.f, 1.f, 0.f}, Space::Parent);
    }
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

float Application::viewportAspect() const {
    const auto& viewport = getWindow()->getRenderViews().front()->getViewport();
    return viewport.extent.width > 0 && viewport.extent.height > 0 ? viewport.getRatio() : _viewportAspect;
}

void Application::frameSubject() {
    using Space = lug::Graphics::Node::TransformSpace;
    _viewportAspect = viewportAspect();
    const auto position = rig().world(scene::eye(_subject != Subject::Grid, _orbit, _viewportAspect));
    // In a narrow portrait window the camera can move beyond the usual far plane.
    const float farPlane = std::max(100.f, position.length() + 25.f);
    auto& camera = *_camera->getCamera();
    if (camera.getZFar() != farPlane) {
        camera.setZFar(farPlane);
    }
    _camera->setPosition(position, Space::Parent);
    camera.lookAt({0.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, Space::World);
    _framedView = camera.getViewMatrix();
}

void Application::setOrbit(const materials::Orbit& orbit, bool automatic) {
    _autoOrbit = automatic;
    _orbit = orbit;
    frameSubject();
}

void Application::onEvent(const lug::Window::Event& event) {
    if (event.type == lug::Window::Event::Type::Close) {
        close();
    }
}

void Application::onFrame(const lug::System::Time& elapsedTime) {
    // The viewport reflects the new extent only after beginFrame succeeds.
    const float aspect = viewportAspect();
    if (aspect != _viewportAspect) {
        _viewportAspect = aspect;
        // Free navigation owns its pose. A running orbit frames itself below.
        if (!_autoOrbit && _camera->getCamera()->getViewMatrix() == _framedView) {
            frameSubject();
        }
    }

    if (_benchmark) {
        if (!_benchmark->tick(getGraphics().getRenderer()->getRenderStats(), elapsedTime.getMilliseconds<double>())) {
            close();
        }
        return;
    }
    if (getInput().wasPressed(_quit)) {
        close();
        return;
    }
    const auto& stats = getGraphics().getRenderer()->getRenderStats();
    if (stats.frame.frameNumber == 1) {
        LUG_LOG.info("Materials: first frame, {} scene draws, {} triangles",
                     stats.frame.sceneDrawCalls, stats.frame.triangles);
    }
    _overlay.record(stats);
    const auto before = _camera->getCamera()->getViewMatrix();
    const auto movementTime = _skipCameraStep ? lug::System::Time{0} : elapsedTime;
    _skipCameraStep = false;
    _cameraMover.onFrame(movementTime);
    // Manual navigation takes over at the current orbit position.
    _autoOrbit = _autoOrbit && (_camera->getCamera()->getViewMatrix() == before);
    if (_autoOrbit) {
        _orbit.advance(movementTime.getSeconds<float>());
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

void Application::drawLightingControls() {
    const ImVec4 accent{0.29f, 0.86f, 0.76f, 1.f};
    ImGui::TextColored(accent, "Lighting");
    ImGui::SetNextItemWidth(-1.f);
    if (ImGui::BeginCombo("##lighting", rig().label)) {
        for (const auto& choice : materials::rigs) {
            const bool selected = choice.preset == rig().preset;
            const bool available = !choice.preset || _environments.count(choice.preset->environment) ||
                                   std::ifstream{choice.preset->environment}.good();
            ImGui::BeginDisabled(!available);
            if (ImGui::Selectable(choice.label, selected)) {
                setLighting(materials::LightingSettings{choice});
            }
            if (selected) ImGui::SetItemDefaultFocus();
            ImGui::EndDisabled();
            if (!available && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip("Missing %s. See samples/materials/README.md", choice.preset->environment);
            }
        }
        ImGui::EndCombo();
    }
    if (!_lightingError.empty()) ImGui::TextWrapped("%s", _lightingError.c_str());
    if (rig().preset) {
        auto edited = _lighting;
        bool changed = ImGui::Checkbox("Diffuse IBL", &edited.diffuse);
        ImGui::SameLine();
        changed |= ImGui::Checkbox("Specular IBL", &edited.specular);
        changed |= ImGui::Checkbox("Directional light", &edited.directional);
        if (changed) setLighting(edited);
        const materials::LightingSettings defaults{rig()};
        const bool modified = !_lighting.diffuse || !_lighting.specular || _lighting.directional != defaults.directional;
        ImGui::BeginDisabled(!modified);
        if (ImGui::Button("Reset lighting")) setLighting(defaults);
        ImGui::EndDisabled();
        if (modified) {
            ImGui::SameLine();
            ImGui::TextColored(accent, "Modified");
        }
    }
    ImGui::Separator();
    ImGui::TextColored(accent, "Subject");
    ImGui::SetNextItemWidth(-1.f);
    if (ImGui::BeginCombo("##subject", materials::label(_subject))) {
        for (auto subject : materials::subjects) {
            const bool selected = subject == _subject;
            if (ImGui::Selectable(materials::label(subject), selected) && !selected) setSubject(subject);
            if (selected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
}

void Application::drawSphereControls() {
    using Iron = materials::RustedIron;
    if (_subject == Subject::Iron) {
        ImGui::TextDisabled("Texture maps   /   2048 x 2048");
        auto maps = _maps;
        ImGui::CheckboxFlags("Base color", &maps, Iron::BaseColor);
        ImGui::CheckboxFlags("Metallic / roughness", &maps, Iron::MetallicRoughness);
        ImGui::CheckboxFlags("Normal map", &maps, Iron::Normal);
        if (maps != _maps) setIronMaps(maps);
    } else {
        const auto& p = materials::calibration[static_cast<size_t>(_subject)];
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
        drawLightingControls();
        if (_subject != Subject::Grid) {
            drawSphereControls();
        } else {
            ImGui::TextDisabled("%d x %d   /   Min roughness 0.05", side, side);
        }
        ImGui::Separator();
        auto& renderer = *getGraphics().getRenderer();
        bool bloom = renderer.isBloomEnabled();
        if (ImGui::Checkbox("Bloom", &bloom)) {
            renderer.isBloomEnabled(bloom);
        }
        ImGui::SameLine();
        ImGui::TextDisabled("MSAA %ux", 1u << static_cast<unsigned>(renderer.getAntialiasing()));
        ImGui::TextDisabled("Home  Reset view    F3  Hide UI");
        if (ImGui::CollapsingHeader("Controls")) {
            ImGui::TextUnformatted("Default bindings\n"
                                   "Arrows          Move camera\n"
                                   "Space / LShift  Up / down\n"
                                   "C / LAlt        Capture / release\n"
                                   "Esc             Quit");
        }
        _overlay.draw(*getWindow()->getRenderViews().front());
    }
    ImGui::End();
    if (_subject == Subject::Grid && _camera->getCamera()->getViewMatrix() == _framedView) {
        drawScales();
    }
}
