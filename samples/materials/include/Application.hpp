#pragma once

#include "SampleBenchmark.hpp"
#include <map>
#include <memory>

#include "RenderStatsOverlay.hpp"
#include "SceneSettings.hpp"
#include "LightingReference.hpp"
#include <array>
#include <lug/Core/Application.hpp>
#include <lug/Core/FreeMovement.hpp>
#include <lug/Graphics/Scene/Scene.hpp>

class Application final : public lug::Core::Application {
public:
    Application();
    bool init(int argc, char* argv[]);
    bool benchmarkComplete() const { return !_benchmark || _benchmark->complete(); }

    void setSubject(materials::Subject subject);
    materials::Subject subject() const { return _subject; }
    const materials::Rig& rig() const { return _lighting.rig; }
    const materials::LightingSettings& lightingSettings() const { return _lighting; }
    bool setLighting(const materials::LightingSettings& settings);
    void setIronMaps(unsigned maps);
    void setOrbit(const materials::Orbit& orbit, bool automatic);

    void onEvent(const lug::Window::Event& event) override;
    void onFrame(const lug::System::Time& elapsedTime) override;

private:
    std::unique_ptr<SampleBenchmark> _benchmark;
    static constexpr int side = materials::scene::gridSide;
    static constexpr int centerIndex = side * side / 2;

    struct Cell {
        lug::Graphics::Scene::Node* node{nullptr};
        lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::Material> material;
    };

    static float factor(int i);
    bool createGrid();
    void positionGrid();
    bool createLights();
    void changeOrientation(const materials::Rig& previous);
    bool createCamera();
    bool createCalibration();
    void resetCamera() { setOrbit({}, false); }
    float viewportAspect() const;
    void frameSubject();
    void drawSphereControls();
    void drawLightingControls();
    void drawOverlay();
    void drawScales();

    lug::Graphics::Resource::SharedPtr<lug::Graphics::Scene::Scene> _scene;
    lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::Mesh> _sphere;
    std::array<Cell, side * side> _grid;
    materials::RustedIron _iron;
    unsigned _maps{materials::scene::initialMaps};
    std::array<lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::Material>, materials::calibration.size()> _calibration;
    materials::Subject _subject{materials::Subject::Grid};
    materials::LightingSettings _lighting;
    std::map<std::string, lighting::Lighting> _environments;
    std::string _lightingError;
    bool _skipCameraStep{false};
    struct PointLight {
        lug::Graphics::Scene::Node* node{nullptr};
        lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::Light> light;
    };
    std::array<PointLight, 4> _points;
    lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::Light> _blackAmbient;
    lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::Light> _sun;
    bool _autoOrbit{false};
    materials::Orbit _orbit;

    lug::Graphics::Scene::Node* _camera{nullptr};
    lug::Math::Mat4x4f _framedView;
    float _viewportAspect{1.f};
    lug::Core::FreeMovement _cameraMover;
    lug::Core::Input::ActionId _resetCamera;
    lug::Core::Input::ActionId _toggleGui;
    RenderStatsOverlay _overlay;
    bool _showGui{true};
};
