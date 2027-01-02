#include "Application.hpp"
#include "../../common/Upscaling.hpp"

#include <algorithm>
#include <fstream>
#include <string>
#include <imgui.h>
#include <lug/Graphics/Builder/Camera.hpp>
#include <lug/Graphics/Builder/Light.hpp>
#include <lug/Graphics/Renderer.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/System/Logger/Logger.hpp>
#if defined(LUG_SYSTEM_WINDOWS)
#include <windows.h>
#endif

Application::Application() : lug::Core::Application{{"Sponza", {0, 1, 0}}} {
    auto& window = getRenderWindowInfo().windowInitInfo;
    window.title = "Lugdunum / Sponza";
    window.width = 1280;
    window.height = 720;

    auto& renderer = getGraphicsInfo().rendererInitInfo;
    renderer.antialiasing = lug::Graphics::Renderer::Antialiasing::NoAA;
    renderer.bloomEnabled = false;
    renderer.gpuProfiling = true;
}

bool Application::init(int argc, char* argv[]) {
    if (!samples::parseUpscaling(argc, argv, getGraphicsInfo().rendererInitInfo)) return false;
    const bool alphaToCoverage = argc == 2 && std::string(argv[1]) == "--alpha-to-coverage";
    if (alphaToCoverage) {
        getGraphicsInfo().rendererInitInfo.antialiasing = lug::Graphics::Renderer::Antialiasing::MSAA4X;
    } else if (argc == 2 && std::string(argv[1]) == "--bounds") {
        _bounds.toggle();
    } else if (argc == 2 && std::string(argv[1]) == "--night") {
        _night = true;
        _showGui = false;
        getRenderWindowInfo().windowInitInfo.title = "Lugdunum / Sponza at night";
        auto& renderer = getGraphicsInfo().rendererInitInfo;
        renderer.bloomOptions.blurThreshold = 0.91f;
    } else if (argc > 1) {
        SampleBenchmark::Options options;
        if (!SampleBenchmark::parseOptions(argc, argv, options) || (!options.lights && !options.postProcess && !options.culling && options.shadows == SampleBenchmark::Shadows::None && options.inspectorModes.empty())) {
            LUG_LOG.error("Usage: sponza [--bounds | --night | --alpha-to-coverage | (--benchmark-lights[-quick] [--no-forward-plus] [--1080p] [--msaa4x] | --benchmark-postprocess[-quick] [--msaa4x] | --benchmark-culling[-quick] | --benchmark-shadows[-quick] | --benchmark-shadow-filtering[-quick] | --benchmark-shadow-cascades[-quick] | --benchmark-shadow-sampling[-quick] | --benchmark-inspector[-quick] A|BCDEF) [--vsync]]");
            return false;
        }
        _night = options.lights;
#if defined(LUG_SYSTEM_WINDOWS)
        // Request physical pixels even on a desktop with display scaling.
        if (options.lights) {
            SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        }
#endif
        if (options.lights) {
            // Keep the client extent independent of the desktop's scaled window borders.
            auto& window = getRenderWindowInfo().windowInitInfo;
            window.style = lug::Window::Style::None;
            window.width = options.fullHD ? 1920 : 1280;
            window.height = options.fullHD ? 1080 : 720;
        }
        _benchmark = std::make_unique<SampleBenchmark>(options);
        getGraphicsInfo().rendererInitInfo.gpuProfiling = _benchmark->usesTimings();
    }

    if (_benchmark && (_benchmark->isPostProcess() || _benchmark->isLights())) {
        _benchmark->configurePostProcess(getGraphicsInfo().rendererInitInfo);
    }
    if (!beginInit(argc, argv)) {
        return false;
    }
    auto& renderer = static_cast<lug::Graphics::Vulkan::Renderer&>(*_graphics.getRenderer());
    if (_benchmark) {
        _benchmark->configurePresentation(renderer);
    }
    if (!finishInit() || !initScene()) {
        LUG_LOG.error("Sponza: failed to initialize the atrium");
        return false;
    }
    if (alphaToCoverage) {
        renderer.setAlphaToCoverageEnabled(true);
        LUG_LOG.info("Sponza: MSAA 4x, Alpha-to-Coverage enabled");
    }
    if (_benchmark) {
        const auto addView = [this](const char* name, lug::Math::Vec3f eye, lug::Math::Vec3f target, lug::Math::Vec3f focus) {
            SampleBenchmark::Scenario scenario{name, true, [this, eye, target]() {
                using Space = lug::Graphics::Node::TransformSpace;
                _camera->setPosition(eye, Space::Parent);
                _camera->getCamera()->lookAt(target, {0.0f, 1.0f, 0.0f}, Space::World);
                return true;
            }};
            if (_benchmark->isLights()) {
                addLightCases(scenario, focus);
            } else if (_benchmark->isPostProcess()) {
                _benchmark->addPostProcessPair(scenario);
            } else if (_benchmark->isShadows()) {
                _benchmark->addShadowCases(scenario, *_sun, 30.f);
            } else if (_benchmark->isInspector()) {
                _benchmark->addInspectorCases(scenario);
            } else {
                _benchmark->addCullingPair(scenario);
            }
        };
        addView("atrium", {0.0f, 1.55f, -0.3f}, {-8.5f, 2.5f, -0.3f}, {-3.5f, 1.8f, -0.3f});
        addView("gallery", {6.5f, 1.55f, -3.8f}, {-7.0f, 1.65f, -3.8f}, {3.0f, 1.8f, -3.8f});
        addView("corner", {7.7f, 1.55f, 2.65f}, {10.3f, 1.55f, 4.4f}, {9.3f, 1.8f, 3.75f});
        return _benchmark->start(renderer, "sponza");
    }

    _cameraMover.setEventSource(*getWindow(), getInput());
    auto& actions = getInput().getActionMap();
    _resetCamera = actions.registerAction("Camera.Reset");
    _toggleBloom = actions.registerAction("Renderer.ToggleBloom");
    _toggleGui = actions.registerAction("Debug.ToggleGui");
    _toggleBounds = actions.registerAction("Debug.ToggleBounds");
    _toggleShadowMap = actions.registerAction("Debug.ToggleShadowMap");
    if (!actions.loadFromFile("config/sponza.ini")) {
        return false;
    }
    const char* local = "config/sponza.local.ini";
    if (std::ifstream{local}) {
        actions.loadOverridesFromFile(local);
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
    using lug::Math::Vec3f;
    using lug::Math::Vec4f;
    views.front()->setClearColor(_night ? Vec3f{0.012f, 0.027f, 0.074f} : Vec3f{0.36f, 0.60f, 0.92f});

    Builder::Light lightBuilder(renderer);
    lightBuilder.setType(Render::Light::Type::Ambient);
    lightBuilder.setColor(_night ? Vec4f{0.012f, 0.026f, 0.073f, 1.f} : Vec4f{0.30f, 0.34f, 0.42f, 1.0f});
    auto ambient = lightBuilder.build();
    lightBuilder.setType(Render::Light::Type::Directional);
    lightBuilder.setColor(_night ? Vec4f{0.21f, 0.54f, 1.35f, 1.f} : Vec4f{2.8f, 2.45f, 2.1f, 1.0f});
    // Match the walkthrough for shadow timings. Keep the older benchmarks reproducible.
    lightBuilder.setDirection({-0.45f, -1.0f, _benchmark && !_benchmark->usesTimings() ? 0.55f : 0.12f});
    Render::DirectionalShadowSettings shadows;
    shadows.enabled = true;
    if (!_benchmark || _benchmark->isPostProcess() || _benchmark->isLights()) {
        shadows.cascadeCount = 3;
        shadows.filter = Render::ShadowFilter::PCF3x3;
    }
    _shadowMap.setDefaults(shadows);
    lightBuilder.setDirectionalShadowSettings(shadows);
    _sun = lightBuilder.build();
    if (!ambient || !_sun) {
        return false;
    }
    _scene->getRoot().attachLight(ambient);
    auto* sunNode = _scene->createSceneNode("sun");
    _scene->getRoot().attachChild(*sunNode);
    sunNode->attachLight(_sun);
    return !_night || initLanterns();
}

void Application::resetCamera() {
    using Space = lug::Graphics::Node::TransformSpace;
    using lug::Math::Vec3f;
    const auto eye = _night ? Vec3f{6.10f, 1.52f, -0.3f} : Vec3f{8.5f, 1.55f, -0.3f};
    _camera->setPosition(eye, Space::Parent);
    _camera->getCamera()->lookAt({-5.0f, _night ? 3.05f : 2.75f, -0.3f}, {0.0f, 1.0f, 0.0f}, Space::World);
}

void Application::onEvent(const lug::Window::Event& event) {
    if (event.type == lug::Window::Event::Type::Close) {
        close();
    }
}

void Application::onFrame(const lug::System::Time& elapsedTime) {
    const auto& stats = _graphics.getRenderer()->getRenderStats();
    if (_benchmark) {
        if (!_benchmark->tick(stats, elapsedTime.getMilliseconds<double>())) {
            close();
        }
        return;
    }
    if (stats.frame.frameNumber == 1) {
        LUG_LOG.info("Sponza: first frame, {} scene draws, {} triangles",
                     stats.frame.sceneDrawCalls, stats.frame.triangles);
        if (_night) {
            LUG_LOG.info("Sponza night: {} lights including ambient and moon, {} culled, {} shadow layers",
                         stats.frame.culling.candidateLights, stats.frame.culling.culledLights, stats.frame.shadowLayers);
        }
    }
    _overlay.record(stats);

    const auto& input = getInput();
    if (input.wasPressed(_toggleBloom)) {
        auto* renderer = _graphics.getRenderer();
        renderer->isBloomEnabled(!renderer->isBloomEnabled());
    }
    if (input.wasPressed(_toggleBounds)) {
        _bounds.toggle();
    }
    if (input.wasPressed(_toggleShadowMap)) {
        _shadowMap.toggle();
        getWindow()->getRenderViews().front()->setShadowDebugMode(lug::Graphics::Render::ShadowDebugMode::Normal);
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
        auto& window = *static_cast<lug::Graphics::Vulkan::Render::Window*>(getWindow());
        const auto& renderer = static_cast<const lug::Graphics::Vulkan::Renderer&>(*_graphics.getRenderer());
        _shadowMap.draw(window, *window.getRenderViews().front(), stats.frame, _sun.get(),
                        renderer.usesShadowComparison());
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
        if (_night) {
            ImGui::TextDisabled("Night   Bloom %s", _graphics.getRenderer()->isBloomEnabled() ? "on" : "off");
        }
        auto& renderer = *_graphics.getRenderer();
        if (renderer.getAntialiasing() != lug::Graphics::Renderer::Antialiasing::NoAA) {
            bool enabled = renderer.isAlphaToCoverageEnabled();
            if (ImGui::Checkbox("Alpha-to-Coverage", &enabled)) {
                renderer.setAlphaToCoverageEnabled(enabled);
            }
        }
        _overlay.draw(view);
        _bounds.drawControls(view);
        if (ImGui::CollapsingHeader("Controls")) {
            ImGui::TextDisabled("Default bindings");
            ImGui::TextUnformatted("Arrows          Move camera\n"
                                   "Space / LShift  Up / down\n"
                                   "C / LAlt        Capture / release\n"
                                   "Home            Reset camera\n"
                                   "B               Toggle bloom\n"
                                   "F3              Toggle overlay\n"
                                   "F4              Toggle bounds\n"
                                   "F5              Shadow map inspector");
        }
    }
    ImGui::End();
}
