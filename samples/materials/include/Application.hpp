#pragma once

#include "RenderStatsOverlay.hpp"
#include <lug/Core/Application.hpp>
#include <lug/Core/FreeMovement.hpp>
#include <lug/Graphics/Scene/Scene.hpp>

class Application final : public lug::Core::Application {
public:
    Application();
    bool init(int argc, char* argv[]);

    void onEvent(const lug::Window::Event& event) override;
    void onFrame(const lug::System::Time& elapsedTime) override;

private:
    bool createGrid();
    bool createLights();
    bool createCamera();
    void resetCamera();
    void drawOverlay();

    lug::Graphics::Resource::SharedPtr<lug::Graphics::Scene::Scene> _scene;
    lug::Graphics::Scene::Node* _camera{nullptr};
    lug::Math::Mat4x4f _homeView;
    lug::Core::FreeMovement _cameraMover;
    lug::Core::Input::ActionId _resetCamera;
    lug::Core::Input::ActionId _toggleGui;
    RenderStatsOverlay _overlay;
    bool _showGui{true};
};
