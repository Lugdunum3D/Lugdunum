#pragma once

#include <lug/Core/Application.hpp>
#include <lug/Graphics/Scene/Scene.hpp>

class Application final : public lug::Core::Application {
public:
    Application();
    bool init(int argc, char* argv[]);

    void onEvent(const lug::Window::Event& event) override;
    void onFrame(const lug::System::Time&) override {}

private:
    bool createScene();
    bool createTriangle();
    bool createCamera();
    bool createLight();

    lug::Graphics::Resource::SharedPtr<lug::Graphics::Scene::Scene> _scene;
};
