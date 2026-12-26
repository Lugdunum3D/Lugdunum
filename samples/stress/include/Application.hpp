#pragma once

#include "SampleBenchmark.hpp"
#include "HelmetMaterials.hpp"
#include "BoundsOverlay.hpp"
#include "RenderStatsOverlay.hpp"
#include <cstddef>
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
    void configureBenchmarks(bool culling);
    void updateGrid();
    void positionCamera(std::size_t visibleRows);
    void applyMaterials();
    void resetCamera();
    void drawOverlay();

    BoundsOverlay _bounds;
    RenderStatsOverlay _overlay;
    bool _showGui{true};

    lug::Graphics::Resource::SharedPtr<lug::Graphics::Scene::Scene> _scene;
    lug::Graphics::Resource::SharedPtr<lug::Graphics::Render::Light> _sun;
    lug::Graphics::Scene::Node* _grid{nullptr};
    lug::Graphics::Scene::Node* _camera{nullptr};
    std::vector<lug::Graphics::Scene::Node*> _helmets;
    std::size_t _preset{3}; // Start with a 10 x 10 grid.

    enum class MaterialMode { Shared, UniqueMaterials, UniqueTextures };
    std::unique_ptr<SampleBenchmark> _benchmark;
    MaterialMode _materialMode{MaterialMode::UniqueTextures};
    HelmetMaterials _materials;

    lug::Core::FreeMovement _cameraMover;
    lug::Core::Input::ActionId _smallerGrid;
    lug::Core::Input::ActionId _largerGrid;
    lug::Core::Input::ActionId _resetCamera;
    lug::Core::Input::ActionId _toggleBloom;
    lug::Core::Input::ActionId _toggleGui;
    lug::Core::Input::ActionId _toggleBounds;
};
