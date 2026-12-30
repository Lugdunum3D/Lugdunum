#include "Application.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <string>
#include <lug/Graphics/Builder/Camera.hpp>
#include <lug/Graphics/Builder/Light.hpp>
#include <lug/Graphics/Builder/SkyBox.hpp>
#include <lug/Graphics/Renderer.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <imgui.h>
#include <lug/Math/Geometry/Trigonometry.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace {
constexpr std::array<std::size_t, 6> gridSizes{{1, 4, 8, 10, 20, 32}};
constexpr const char* modeNames[] = {"Shared Material", "Unique Materials", "Unique Textures"};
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
    if (argc > 1) {
        SampleBenchmark::Options options;
        if (!SampleBenchmark::parseOptions(argc, argv, options) || options.lights) {
            LUG_LOG.error("Usage: stress [(--benchmark-postprocess[-quick] [--msaa4x] | --benchmark | --benchmark-quick | --benchmark-culling | --benchmark-culling-quick | --benchmark-shadows[-quick] | --benchmark-shadow-filtering[-quick] | --benchmark-shadow-cascades[-quick] | --benchmark-shadow-sampling[-quick] | --benchmark-inspector[-quick] A|BCDEF) [--vsync]]");
            return false;
        }
        _benchmark = std::make_unique<SampleBenchmark>(options);
        if (_benchmark->isPostProcess()) {
            _benchmark->configurePostProcess(getGraphicsInfo().rendererInitInfo);
            getRenderWindowInfo().windowInitInfo.width = 1280;
            _materialMode = MaterialMode::Shared;
        } else if (_benchmark->isInspector() || _benchmark->isShadows()) {
            getGraphicsInfo().rendererInitInfo.gpuProfiling = _benchmark->isShadows();
            getRenderWindowInfo().windowInitInfo.width = 1280;
            getGraphicsInfo().rendererInitInfo.antialiasing = lug::Graphics::Renderer::Antialiasing::NoAA;
            getGraphicsInfo().rendererInitInfo.bloomEnabled = false;
            _materialMode = MaterialMode::Shared;
        } else {
            configureBenchmarks(options.culling);
        }
    }

    if (!beginInit(argc, argv)) {
        return false;
    }
    auto& renderer = static_cast<lug::Graphics::Vulkan::Renderer&>(*_graphics.getRenderer());
    if (_benchmark) {
        // finishInit creates the window and its swapchain.
        _benchmark->configurePresentation(renderer);
    }
    if (!finishInit()) {
        return false;
    }
    if (!initScene()) {
        LUG_LOG.error("Stress: failed to initialize the scene");
        return false;
    }

    if (_benchmark) {
        if (_benchmark->isPostProcess()) {
            updateGrid();
            _benchmark->addPostProcessPair({"helmets", true, [] { return true; }, gridSizes[_preset]});
        } else if (_benchmark->isShadows()) {
            // The camera backs up to 88.4 units for the largest grid. Use the same shadow distance for all three grids.
            for (std::size_t preset = 0; preset < gridSizes.size(); ++preset) {
                if (gridSizes[preset] >= 10) {
                    _benchmark->addShadowCases({"helmets", true, [this, preset]() {
                        _preset = preset;
                        updateGrid();
                        return true;
                    }, gridSizes[preset]}, *_sun, 100.f);
                }
            }
        } else if (_benchmark->isInspector()) {
            updateGrid();
            _benchmark->addInspectorCases({"helmets", true, [] { return true; }, gridSizes[_preset]});
        }
        return _benchmark->start(renderer, "stress");
    }

    _cameraMover.setEventSource(*getWindow(), getInput());
    auto& actions = getInput().getActionMap();
    _smallerGrid = actions.registerAction("Stress.SmallerGrid");
    _largerGrid = actions.registerAction("Stress.LargerGrid");
    _resetCamera = actions.registerAction("Stress.ResetCamera");
    _toggleBloom = actions.registerAction("Renderer.ToggleBloom");
    _toggleGui = actions.registerAction("Debug.ToggleGui");
    _toggleBounds = actions.registerAction("Debug.ToggleBounds");
    if (!actions.loadFromFile("config/stress.ini")) {
        return false;
    }
    const char* local = "config/stress.local.ini";
    if (std::ifstream{local}) {
        actions.loadOverridesFromFile(local);
    }

    updateGrid();
    return static_cast<lug::Graphics::Vulkan::Render::Window*>(getWindow())->initGui();
}

void Application::configureBenchmarks(bool culling) {
    for (std::size_t preset = 0; preset < gridSizes.size(); ++preset) {
        const auto side = gridSizes[preset];
        if (culling) {
            if (side < 10) {
                continue;
            }
            const auto pair = [this, preset, side](const char* view, std::size_t rows) {
                _benchmark->addCullingPair({view, false, [this, preset, rows]() {
                    _preset = preset;
                    _materialMode = MaterialMode::Shared;
                    _graphics.getRenderer()->isBloomEnabled(false);
                    updateGrid();
                    positionCamera(rows);
                    return true;
                }, side, modeNames[0], false});
            };
            pair("full", side);
            pair("partial", side / 2);
            pair("low", (side + 5) / 10);
            continue;
        }

        for (auto mode : {MaterialMode::Shared, MaterialMode::UniqueMaterials, MaterialMode::UniqueTextures}) {
            for (bool bloom : {false, true}) {
                _benchmark->add({"full", true, [this, preset, mode, bloom]() {
                    _preset = preset;
                    _materialMode = mode;
                    _graphics.getRenderer()->isBloomEnabled(bloom);
                    updateGrid();
                    // A fallback to shared materials would invalidate this measurement.
                    return _materialMode == mode;
                }, side, modeNames[static_cast<int>(mode)], bloom});
            }
        }
    }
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
    if (!instance || instance->materials.size() != 1 || !instance->materials.front()) {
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
    if (_benchmark && _benchmark->isInspector()) {
        Render::DirectionalShadowSettings shadows;
        shadows.enabled = true;
        lightBuilder.setDirectionalShadowSettings(shadows);
    }
    _sun = lightBuilder.build();
    if (!ambient || !_sun) {
        return false;
    }
    _scene->getRoot().attachLight(ambient);
    auto* light = _scene->createSceneNode("sun");
    _scene->getRoot().attachChild(*light);
    light->attachLight(_sun);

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
        const float x = static_cast<float>(i % side) - center;
        const float y = center - static_cast<float>(i / side);
        node.setPosition({x * spacing, y * spacing, 0.0f}, Space::Parent);
    }

    applyMaterials();
    resetCamera();
}

void Application::applyMaterials() {
    const auto side = gridSizes[_preset];
    const auto count = side * side;
    const auto mesh = _helmets.front()->getMeshInstance()->mesh;

    // Always use the imported material as the source, even when the first node has an override.
    const HelmetMaterials::Grid* variants = nullptr;
    if (_materialMode != MaterialMode::Shared) {
        const auto& source = *mesh->getPrimitiveSets().front().material;
        variants = _materials.getUnique(*_graphics.getRenderer(), source, side,
                                        _materialMode == MaterialMode::UniqueTextures);
        if (!variants) {
            LUG_LOG.error("Stress: could not build unique materials, reverting to the shared material");
            _materialMode = MaterialMode::Shared;
        }
    }
    for (std::size_t i = 0; i < count; ++i) {
        _helmets[i]->attachMeshInstance(mesh, variants ? (*variants)[i] : nullptr);
    }
    _overlay.reset();
    LUG_LOG.info("Stress: {} x {} grid, helmets={}, materials={}, base textures={}",
                 side, side, count, variants ? variants->size() : 1, _materialMode == MaterialMode::UniqueTextures ? count : 1);
}

void Application::resetCamera() {
    positionCamera(gridSizes[_preset]);
}

void Application::positionCamera(std::size_t visibleRows) {
    // Translate parallel to the grid so distance, orientation and projected size stay fixed.
    const float halfHeight = spacing * static_cast<float>(gridSizes[_preset]) * 0.5f;
    const float slope = std::tan(lug::Math::Geometry::radians(fovY * 0.5f));
    const float distance = 1.5f + halfHeight / slope;
    // At the far face of the helmet bounds (one unit behind the centre), place
    // the bottom plane halfway between the last retained row and the first rejected row.
    const float y = visibleRows == gridSizes[_preset] ? 0.0f :
        (distance + 1.0f) * slope + halfHeight - static_cast<float>(visibleRows) * spacing;
    _camera->setPosition({distance, y, 0.0f}, Space::Parent);
    _camera->getCamera()->lookAt({0.0f, y, 0.0f}, {0.0f, 1.0f, 0.0f}, Space::World);
}

void Application::onEvent(const lug::Window::Event& event) {
    if (event.type == lug::Window::Event::Type::Close) {
        close();
    }
}

void Application::onFrame(const lug::System::Time& elapsedTime) {
    auto* renderer = _graphics.getRenderer();
    if (_benchmark) {
        // This interval covers the last presented frame, whose counters are now available.
        if (!_benchmark->tick(renderer->getRenderStats(), elapsedTime.getMilliseconds<double>())) {
            close();
        }
        return;
    }
    _overlay.record(renderer->getRenderStats());

    const auto& input = getInput();
    if (input.wasPressed(_toggleBounds)) {
        _bounds.toggle();
    }
    if (input.wasPressed(_toggleGui)) {
        _showGui = !_showGui;
    }
    if (input.wasPressed(_toggleBloom)) {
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
    if (_showGui) {
        drawOverlay();
    }
    _cameraMover.onFrame(elapsedTime);
    _bounds.draw(_scene->getRoot(), *getWindow()->getRenderViews().front());
}

void Application::drawOverlay() {
    auto* renderer = _graphics.getRenderer();
    const auto size = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({12.0f, 12.0f}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints({280.0f, 0.0f}, {280.0f, std::max(80.0f, size.y - 24.0f)});
    ImGui::SetNextWindowBgAlpha(0.94f);
    if (ImGui::Begin("Lugdunum  /  Stress", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const auto samples = 1u << static_cast<unsigned>(renderer->getAntialiasing());
        ImGui::TextDisabled("Vulkan   %.0f x %.0f   MSAA %ux", size.x, size.y, samples);
        auto& view = *getWindow()->getRenderViews().front();
        _overlay.draw(view);

        if (ImGui::CollapsingHeader("Scene", ImGuiTreeNodeFlags_DefaultOpen)) {
            const auto side = gridSizes[_preset];
            const auto label = [](std::size_t n) {
                return std::to_string(n) + " x " + std::to_string(n);
            };
            ImGui::SetNextItemWidth(108.0f);
            if (ImGui::BeginCombo("##Grid", label(side).c_str())) {
                for (std::size_t i = 0; i < gridSizes.size(); ++i) {
                    const bool selected = i == _preset;
                    if (ImGui::Selectable(label(gridSizes[i]).c_str(), selected) && !selected) {
                        _preset = i;
                        updateGrid();
                    }
                    if (selected) {
                        ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            const auto count = gridSizes[_preset] * gridSizes[_preset];
            ImGui::Text("%zu helmet%s", count, count == 1 ? "" : "s");

            int mode = static_cast<int>(_materialMode);
            ImGui::SetNextItemWidth(178.0f);
            if (ImGui::Combo("Mode", &mode, modeNames, IM_ARRAYSIZE(modeNames))) {
                _materialMode = static_cast<MaterialMode>(mode);
                applyMaterials();
            }
            ImGui::TextDisabled("Materials %zu    Base textures %zu",
                                _materialMode == MaterialMode::Shared ? 1 : count,
                                _materialMode == MaterialMode::UniqueTextures ? count : 1);

            bool bloom = renderer->isBloomEnabled();
            if (ImGui::Checkbox("Bloom", &bloom)) {
                renderer->isBloomEnabled(bloom);
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(!bloom);
            float threshold = renderer->getBlurThreshold();
            ImGui::SetNextItemWidth(104.0f);
            if (ImGui::SliderFloat("Threshold", &threshold, 0.0f, 1.0f, "%.2f")) {
                renderer->setBlurThreshold(threshold);
            }
            ImGui::EndDisabled();
            if (ImGui::Button("Reset camera", {-1.0f, 0.0f})) {
                resetCamera();
            }
        }
        _bounds.drawControls(view);
        if (ImGui::CollapsingHeader("Controls")) {
            ImGui::TextDisabled("Default bindings");
            ImGui::TextUnformatted("Page Up / Down    Grid size\n"
                                   "Home              Reset camera\n"
                                   "B                 Bloom\n"
                                   "F3                Toggle overlay\n"
                                   "F4                Toggle bounds\n"
                                   "Arrows            Move camera\n"
                                   "Space / LShift    Up / down\n"
                                   "C / LAlt          Capture / release");
        }
    }
    ImGui::End();
}
