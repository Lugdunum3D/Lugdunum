#pragma once

#include "BoundsOverlay.hpp"
#include "RenderStatsOverlay.hpp"
#include "ShadowMapOverlay.hpp"
#include "SampleBenchmark.hpp"
#include <memory>
#include <vector>
#include <lug/Core/Application.hpp>
#include <lug/Core/FreeMovement.hpp>
#include <lug/Graphics/Scene/Scene.hpp>

class Application final : public lug::Core::Application {
public:
    Application();
    bool init(int argc, char* argv[]);
    bool benchmarkComplete() const { return !_benchmark || _benchmark->complete(); }

    void onEvent(const lug::Window::Event& event) override;
    void onFrame(const lug::System::Time& elapsedTime) override;

private:
    bool initScene();
    bool initLanterns();
    void addLightCases(SampleBenchmark::Scenario scenario, lug::Math::Vec3f focus);
    bool configureLights(unsigned count, unsigned spots, bool overlap, lug::Math::Vec3f focus);
    void resetCamera();
    void drawOverlay();

    lug::Graphics::Resource::SharedPtr<lug::Graphics::Scene::Scene> _scene;
    lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::Light> _sun;
    lug::Graphics::Scene::Node* _camera{nullptr};
    lug::Core::FreeMovement _cameraMover;
    lug::Core::Input::ActionId _quit;
    lug::Core::Input::ActionId _resetCamera;
    lug::Core::Input::ActionId _toggleBloom;
    lug::Core::Input::ActionId _toggleGui;
    lug::Core::Input::ActionId _toggleBounds;
    lug::Core::Input::ActionId _toggleShadowMap;
    struct BenchmarkLight {
        lug::Graphics::Scene::Node* node;
        lug::Math::Vec3f position;
    };
    std::vector<BenchmarkLight> _benchmarkLights;
    std::unique_ptr<SampleBenchmark> _benchmark;
    BoundsOverlay _bounds;
    RenderStatsOverlay _overlay;
    ShadowMapOverlay _shadowMap;
    bool _night{false};
    bool _showGui{true};
};
