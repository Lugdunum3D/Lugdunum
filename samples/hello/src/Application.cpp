#include "Application.hpp"
#include <algorithm>
#include <fstream>
#include <numeric>

// TODO: Remove this when the ResourceManager is done
#include <lug/Graphics/Builder/Camera.hpp>
#include <lug/Graphics/Builder/Light.hpp>
#include <lug/Graphics/Builder/SkyBox.hpp>
#include <lug/Graphics/Builder/Texture.hpp>
#include <lug/Graphics/Renderer.hpp>
#include <lug/Graphics/Scene/Node.hpp>
#include <lug/Graphics/Scene/Scene.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/Graphics/Vulkan/Render/Texture.hpp>
#include <lug/Graphics/Vulkan/Render/SkyBox.hpp>
#include <lug/Math/Geometry/Trigonometry.hpp>

#include <imgui.h>

Application::Application() : lug::Core::Application::Application{{"hello", {0, 1, 0}}} {
    getRenderWindowInfo().windowInitInfo.title = "Hello";

    // We can set the display mode, by default to full
    getGraphicsInfo().rendererInitInfo.displayMode = ::lug::Graphics::Renderer::DisplayMode::Full;

    // Set the antialiasing to MSAA 4x
    getGraphicsInfo().rendererInitInfo.antialiasing = ::lug::Graphics::Renderer::Antialiasing::MSAA4X;
}

void applyIBL(const lug::Graphics::Scene::Node* node, lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::SkyBox> irradianceMap, lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::SkyBox> prefilteredMap) {
    const lug::Graphics::Scene::Node::MeshInstance* meshInstance = node->getMeshInstance();
    if (meshInstance) {
        for (auto& material: meshInstance->materials) {
            material->setIrradianceMap(irradianceMap);
            material->setPrefilteredMap(prefilteredMap);
        }
    }

    for (const auto& child : node->getChildren()) {
        applyIBL(static_cast<const lug::Graphics::Scene::Node*>(child), irradianceMap, prefilteredMap);
    }
}

bool Application::init(int argc, char* argv[]) {
    if (!SampleBenchmark::parsePostProcess(argc, argv, _benchmark)) {
        return false;
    }
    if (_benchmark) {
        _benchmark->configurePostProcess(getGraphicsInfo().rendererInitInfo);
        getRenderWindowInfo().windowInitInfo.width = 1280;
        getRenderWindowInfo().windowInitInfo.height = 720;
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
    lug::Graphics::Resource::SharedPtr<lug::Graphics::Resource> sceneResource = renderer->getResourceManager()->loadFile("models/DamagedHelmet/DamagedHelmet.gltf");
    if (!sceneResource) {
        return false;
    }

    _scene = lug::Graphics::Resource::SharedPtr<lug::Graphics::Scene::Scene>::cast(sceneResource);

    // Adjust the model
    {
        lug::Graphics::Scene::Node* node = _scene->getSceneNode("UnityGlTF_correctionMatrix");
        node->rotate(lug::Math::Geometry::radians(270.0f), {0.0f, 1.0f, 0.0f}, lug::Graphics::Node::TransformSpace::World);
    }

    // Attach camera
    {
        lug::Graphics::Builder::Camera cameraBuilder(*renderer);

        cameraBuilder.setFovY(45.0f);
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
        node->setPosition({5.0f, 0.0f, 0.0f}, lug::Graphics::Node::TransformSpace::World);
        // Look at once
        node->getCamera()->lookAt({0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, lug::Graphics::Node::TransformSpace::World);

        // Attach the camera node to the mover
        _cameraMover.setTargetNode(*node);

        // Attach camera to RenderView
        {
            auto& renderViews = _graphics.getRenderer()->getWindow()->getRenderViews();

            LUG_ASSERT(renderViews.size() > 0, "There should be at least 1 render view");

            renderViews[0]->attachCamera(camera);
        }
    }

    // Attach ambient light to the root node
    {
        lug::Graphics::Builder::Light lightBuilder(*renderer);

        lightBuilder.setType(lug::Graphics::Render::Light::Type::Ambient);
        lightBuilder.setColor({0.01f, 0.01f, 0.01f, 1.0f});

        lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::Light> light = lightBuilder.build();
        if (!light) {
            LUG_LOG.error("Application: Can't create the ambient light");
            return false;
        }

        _scene->getRoot().attachLight(light);
    }

    // Attach directional light
    {
        lug::Graphics::Builder::Light lightBuilder(*renderer);

        lightBuilder.setType(lug::Graphics::Render::Light::Type::Directional);
        lightBuilder.setColor({2.0f, 2.0f, 2.0f, 1.0f});
        lightBuilder.setDirection({-5.0f, -5.0f, -5.0f});

        lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::Light> light = lightBuilder.build();
        if (!light) {
            LUG_LOG.error("Application: Can't create the directional light");
            return false;
        }

        lug::Graphics::Scene::Node* node = _scene->createSceneNode("light");
        _scene->getRoot().attachChild(*node);

        node->attachLight(light);
    }

    // Attach skyBox
    {
        lug::Graphics::Builder::SkyBox skyBoxBuilder(*renderer);

        skyBoxBuilder.setMagFilter(lug::Graphics::Render::Texture::Filter::Linear);
        skyBoxBuilder.setMinFilter(lug::Graphics::Render::Texture::Filter::Linear);

        skyBoxBuilder.setBackgroundFilename("textures/Road_to_MonumentValley/Background.jpg");
        skyBoxBuilder.setEnvironnementFilename("textures/Road_to_MonumentValley/Environnement.hdr");

        lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::SkyBox> skyBox = skyBoxBuilder.build();
        if (!skyBox) {
            LUG_LOG.error("Application::init Can't create skyBox");
            return false;
        }

        lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::SkyBox> irradianceMap = skyBox->createIrradianceMap(*renderer);

        if (!irradianceMap) {
            LUG_LOG.error("Application::init Can't create irradiance map");
            return false;
        }

        lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::SkyBox> prefilteredMap = skyBox->createPrefilteredMap(*renderer);

        if (!prefilteredMap) {
            LUG_LOG.error("Application::init Can't create prefiltered map");
            return false;
        }

        _scene->setSkyBox(skyBox);
        applyIBL(&_scene->getRoot(), irradianceMap, prefilteredMap);
    }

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
            auto texture = lug::Graphics::Resource::SharedPtr<lug::Graphics::Vulkan::Render::Texture>::cast(
                lug::Graphics::Vulkan::Render::SkyBox::getBrdfLut());
            if (texture) {
                ImGui::Image(reinterpret_cast<ImTextureID>(texture.get()), {200.0f, 200.0f});
            }
        }
        ImGui::TextDisabled("Dear ImGui %s", ImGui::GetVersion());
    }
    ImGui::End();
}
