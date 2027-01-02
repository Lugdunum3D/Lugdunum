#pragma once

#include "SampleBenchmark.hpp"
#include <memory>

#include <array>
#include <lug/Core/Application.hpp>
#include <lug/Core/FreeMovement.hpp>
#include <lug/Graphics/Render/Texture.hpp>

class Application : public ::lug::Core::Application {
public:
    Application();

    Application(const Application&) = delete;
    Application(Application&&) = delete;

    Application& operator=(const Application&) = delete;
    Application& operator=(Application&&) = delete;

    ~Application() override final = default;

    bool init(int argc, char* argv[]);
    bool benchmarkComplete() const { return !_benchmark || _benchmark->complete(); }

    void onEvent(const lug::Window::Event& event) override final;
    void onFrame(const lug::System::Time& elapsedTime) override final;

private:
    std::unique_ptr<SampleBenchmark> _benchmark;
    lug::Graphics::Resource::SharedPtr<lug::Graphics::Scene::Scene> _scene;
    lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::Texture> _texture;
    lug::Core::FreeMovement _cameraMover;
    lug::Core::Input::ActionId _quit;
    lug::Core::Input::ActionId _previousDisplayMode;
    lug::Core::Input::ActionId _nextDisplayMode;
    lug::Core::Input::ActionId _toggleBloom;
    lug::Core::Input::ActionId _increaseBloomThreshold;
    lug::Core::Input::ActionId _decreaseBloomThreshold;
    lug::Core::Input::ActionId _toggleGui;
    void drawOverlay();

    std::array<float, 120> _frameTimes{};
    int _frameCount{0};
    int _frameCursor{0};
    bool _showGui{true};
    char _actionFilter[64]{};
};
