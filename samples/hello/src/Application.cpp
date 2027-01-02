#include "Application.hpp"
#include "../../common/Upscaling.hpp"
#include <algorithm>
#include <fstream>
#include <numeric>

#include "LightingPreset.hpp"
#include "Reference.hpp"
#include <lug/Graphics/Builder/Camera.hpp>
#include <lug/Graphics/Renderer.hpp>
#include <lug/Graphics/Scene/Node.hpp>
#include <lug/Graphics/Scene/Scene.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/Graphics/Vulkan/Render/Texture.hpp>
#include <lug/Math/Geometry/Trigonometry.hpp>

#include <imgui.h>

Application::Application() : lug::Core::Application::Application{{"hello", {0, 1, 0}}} {
    getRenderWindowInfo().windowInitInfo.title = "Hello";

    // We can set the display mode, by default to full
    getGraphicsInfo().rendererInitInfo.displayMode = ::lug::Graphics::Renderer::DisplayMode::Full;

    // Set the antialiasing to MSAA 4x
    getGraphicsInfo().rendererInitInfo.antialiasing = ::lug::Graphics::Renderer::Antialiasing::MSAA4X;
}

namespace {

void collectBounds(const lug::Graphics::Scene::Node& node, lug::Math::Geometry::BoundingBoxf& bounds) {
    if (const auto* instance = node.getMeshInstance()) {
        for (const auto& box : instance->worldBounds) {
            bounds.merge(box);
        }
    }
    for (const auto* child : node.getChildren()) {
        collectBounds(*static_cast<const lug::Graphics::Scene::Node*>(child), bounds);
    }
}

} // namespace

bool Application::init(int argc, char* argv[]) {
    bool fullHD = false;
    if (!samples::parseDisplayOptions(argc, argv, getGraphicsInfo().rendererInitInfo, fullHD)) return false;
    if (!SampleBenchmark::parsePostProcess(argc, argv, _benchmark)) {
        return false;
    }
    hello::Reference reference;
    if (!_benchmark && !reference.parse(argc, argv)) {
        LUG_LOG.error("Expected [--1080p] [--bilinear | --fsr-quality] [--reference=legacy|monument|workshop|khronos|pex [--view=front|three-quarter|visor] [--no-msaa]]");
        return false;
    }
    if (reference.enabled()) {
        auto& info = getGraphicsInfo().rendererInitInfo;
        info.bloomEnabled = reference.presentation();
        if (reference.presentation()) {
            info.bloomOptions.blurThreshold = 1.f;
        }
        if (reference.noMsaa) {
            info.antialiasing = lug::Graphics::Renderer::Antialiasing::NoAA;
        }
        getRenderWindowInfo().windowInitInfo.title = "Lugdunum / Hello - " + reference.name;
        _showGui = false;
    }
    if (fullHD) {
        samples::setBorderlessResolution(getRenderWindowInfo().windowInitInfo, fullHD);
    } else if (_benchmark || reference.enabled()) {
        getRenderWindowInfo().windowInitInfo.width = 1280;
        getRenderWindowInfo().windowInitInfo.height = 720;
    }
    if (_benchmark) {
        _benchmark->configurePostProcess(getGraphicsInfo().rendererInitInfo);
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

    _cameraMover.setEventSource(*getWindow(), getInput());
    auto& actions = getInput().getActionMap();
    _quit = actions.registerAction("Application.Quit");
    _previousDisplayMode = actions.registerAction("Renderer.PreviousDisplayMode");
    _nextDisplayMode = actions.registerAction("Renderer.NextDisplayMode");
    _toggleBloom = actions.registerAction("Renderer.ToggleBloom");
    _increaseBloomThreshold = actions.registerAction("Renderer.IncreaseBloomThreshold");
    _decreaseBloomThreshold = actions.registerAction("Renderer.DecreaseBloomThreshold");
    _toggleGui = actions.registerAction("Debug.ToggleGui");
    if (!actions.loadFromFile("config/input.ini")) {
        return false;
    }
    const char* local = "config/input.local.ini";
    if (std::ifstream{local}) {
        actions.loadOverridesFromFile(local); // Keep the defaults if a local edit is invalid.
    }

    // Load scene
    lug::Graphics::Renderer* renderer = _graphics.getRenderer();
    const auto preset = reference.lightingPreset();
    const auto* model = reference.khronos() ? "lighting/helmet/DamagedHelmet.gltf" : "models/DamagedHelmet/DamagedHelmet.gltf";
    for (const auto* file : {model, preset.environment, preset.background}) {
        if (!std::ifstream{file}) {
            LUG_LOG.error("Missing {}. For the optional references run cmake -P samples/common/LightingAssets.cmake, "
                          "then reconfigure and rebuild Hello.", file);
            return false;
        }
    }
    auto sceneResource = renderer->getResourceManager()->loadFile(model);
    if (!sceneResource) {
        LUG_LOG.error("Cannot load {}", model);
        return false;
    }
    _scene = lug::Graphics::Resource::SharedPtr<lug::Graphics::Scene::Scene>::cast(sceneResource);

    // Both files have one root. Align the model and camera together to keep
    // the background and reflections in the same coordinate system.
    // PEX's rotated panorama maps the front of the helmet to longitude 0.25
    // (world -Z in Lugdunum). The legacy interactive view still faces +X.
    const auto& roots = _scene->getRoot().getChildren();
    if (roots.size() != 1) {
        LUG_LOG.error("Expected a single model root in {}", model);
        return false;
    }
    if (!reference.enabled() || reference.khronos()) {
        roots.front()->rotate(lug::Math::Geometry::radians(reference.enabled() ? 180.f : 270.f),
                              {0.f, 1.f, 0.f}, lug::Graphics::Node::TransformSpace::World);
    }

    hello::Pose pose;
    if (reference.enabled()) {
        lug::Math::Geometry::BoundingBoxf bounds;
        collectBounds(_scene->getRoot(), bounds);
        if (!reference.frame(bounds, pose)) {
            LUG_LOG.error("Cannot frame the helmet with invalid bounds");
            return false;
        }
        LUG_LOG.info("Hello: {} / {} / {} / {}", reference.name, preset.name, model, reference.view);
    }

    // Attach camera
    {
        lug::Graphics::Builder::Camera cameraBuilder(*renderer);

        cameraBuilder.setFovY(hello::fovY);
        cameraBuilder.setZNear(0.1f);
        cameraBuilder.setZFar(100.0f);

        lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::Camera::Camera> camera = cameraBuilder.build();
        if (!camera) {
            LUG_LOG.error("Application: Can't create the camera");
            return false;
        }

        lug::Graphics::Scene::Node* node = _scene->createSceneNode("camera");
        _scene->getRoot().attachChild(*node);

        node->attachCamera(camera);

        // Set initial position of the camera
        node->setPosition(pose.eye, lug::Graphics::Node::TransformSpace::World);
        // Look at once
        node->getCamera()->lookAt(pose.target, {0.0f, 1.0f, 0.0f}, lug::Graphics::Node::TransformSpace::World);

        // Attach the camera node to the mover
        _cameraMover.setTargetNode(*node);

        // Attach camera to RenderView
        {
            auto& renderViews = _graphics.getRenderer()->getWindow()->getRenderViews();

            LUG_ASSERT(renderViews.size() > 0, "There should be at least 1 render view");

            renderViews[0]->attachCamera(camera);
        }
    }

    lighting::Lighting lighting;
    if (!lighting.init(*renderer, *_scene, preset)) {
        return false;
    }
    lighting.apply(_scene->getRoot());

    if (_benchmark) {
        _benchmark->addPostProcessPair({"helmet", true, [] { return true; }});
        return _benchmark->start(vulkan, "hello");
    }
    return vulkan.getRenderWindow()->initGui();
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
    const auto& input = getInput();
    if (input.wasPressed(_quit)) {
        close();
        return;
    }
    auto* renderer = _graphics.getRenderer();
    if (input.wasPressed(_previousDisplayMode) || input.wasPressed(_nextDisplayMode)) {
        const auto mode = static_cast<uint32_t>(renderer->getDisplayMode());
        const auto step = input.wasPressed(_previousDisplayMode) ? 7u : 1u;
        renderer->setDisplayMode(static_cast<lug::Graphics::Renderer::DisplayMode>((mode + step) % 8));
    }
    if (input.wasPressed(_toggleBloom)) {
        renderer->isBloomEnabled(!renderer->isBloomEnabled());
    }
    if (input.wasPressed(_increaseBloomThreshold)) {
        renderer->setBlurThreshold(renderer->getBlurThreshold() + 0.05f);
    }
    if (input.wasPressed(_decreaseBloomThreshold)) {
        renderer->setBlurThreshold(renderer->getBlurThreshold() - 0.05f);
    }
    if (input.wasPressed(_toggleGui)) {
        _showGui = !_showGui;
    }

    // Record wall-clock frame intervals even while the overlay is hidden.
    const float ms = elapsedTime.getMilliseconds<float>();
    if (ms > 0.0f) {
        const int capacity = static_cast<int>(_frameTimes.size());
        _frameTimes[_frameCursor] = ms;
        _frameCursor = (_frameCursor + 1) % capacity;
        _frameCount = std::min(capacity, _frameCount + 1);
    }
    if (_showGui) {
        drawOverlay();
    }
    _cameraMover.onFrame(elapsedTime);
}

void Application::drawOverlay() {
    const ImVec4 accent{0.29f, 0.86f, 0.76f, 1.0f};
    const auto& io = ImGui::GetIO();
    ImGui::SetNextWindowPos({12.0f, 12.0f}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints({254.0f, 0.0f}, {340.0f, std::max(80.0f, io.DisplaySize.y - 24.0f)});
    ImGui::SetNextWindowBgAlpha(0.94f);
    if (ImGui::Begin("Lugdunum  /  Hello", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const auto* renderer = _graphics.getRenderer();
        ImGui::TextDisabled("Vulkan   %.0f x %.0f   Bloom %s", io.DisplaySize.x, io.DisplaySize.y,
                            renderer->isBloomEnabled() ? "on" : "off");
        if (ImGui::CollapsingHeader("Performance", ImGuiTreeNodeFlags_DefaultOpen) && _frameCount > 0) {
            const auto end = _frameTimes.begin() + _frameCount;
            const float mean = std::accumulate(_frameTimes.begin(), end, 0.0f) / _frameCount;
            const float peak = *std::max_element(_frameTimes.begin(), end);
            ImGui::TextColored(accent, "%.1f FPS", 1000.0f / mean);
            ImGui::SameLine(105.0f);
            ImGui::Text("%.2f ms / frame", mean);
            ImGui::PushStyleColor(ImGuiCol_PlotLines, accent);
            ImGui::PlotLines("##FrameTimes", _frameTimes.data(), _frameCount, _frameCursor % _frameCount,
                             nullptr, 0.0f, std::max(20.0f, peak * 1.1f), {230.0f, 52.0f});
            ImGui::PopStyleColor();
            ImGui::TextDisabled("Last %d frames   Max %.1f ms", _frameCount, peak);
        }
        if (ImGui::CollapsingHeader("Input")) {
            ImGui::TextDisabled("Esc   Quit (default)");
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputTextWithHint("##Filter", "Filter actions", _actionFilter, sizeof(_actionFilter));
            const auto& input = getInput();
            const auto& actions = input.getActionMap();
            for (auto id : actions.getActions()) {
                const auto& name = actions.getActionName(id);
                if (name.find(_actionFilter) != std::string::npos) {
                    if (input.isDown(id)) {
                        ImGui::TextColored(accent, "[x] %s", name.c_str());
                    } else {
                        ImGui::TextDisabled("[ ] %s", name.c_str());
                    }
                }
            }
        }
        if (ImGui::CollapsingHeader("BRDF LUT", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (auto* texture = static_cast<const lug::Graphics::Vulkan::Renderer*>(renderer)->getBrdfLut()) {
                ImGui::Image(reinterpret_cast<ImTextureID>(texture), {200.0f, 200.0f});
            }
        }
        ImGui::TextDisabled("Dear ImGui %s", ImGui::GetVersion());
    }
    ImGui::End();
}
