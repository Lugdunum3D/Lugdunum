#pragma once

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "RenderStatsOverlay.hpp"
#include "ShadowMapOverlay.hpp"
#include "ShadowBenchmark.hpp"
#include <lug/Graphics/Renderer.hpp>
#include <lug/Graphics/RenderStats.hpp>

namespace lug {
namespace Graphics {
namespace Render {
class Light;
}
namespace Vulkan {
class Renderer;
}
}
}

class SampleBenchmark {
public:
    enum class Shadows { None, Resolution, Filtering, Cascades, Sampling };

    struct Options {
        bool quick{false};
        bool vsync{false};
        bool culling{false};
        bool postProcess{false};
        bool msaa4x{false};
        bool lights{false};
        bool exhaustiveLights{false};
        bool fullHD{false};
        Shadows shadows{Shadows::None};
        std::string inspectorModes; // A alone (no ImGui), or an ordered sequence of B through F.
    };

    struct Scenario {
        const char* view;
        bool culling;
        std::function<bool()> configure;
        // Keep the existing Stress CSV columns. Sponza leaves the grid fields empty.
        std::size_t gridSide{0};
        const char* mode{""};
        bool bloom{false};
        ShadowBenchmark::Case shadow{};
        unsigned localLights{0};
        unsigned spotLights() const { return localLights / 4; }
    };

    static bool parseOptions(int argc, char* argv[], Options& options);
    // Hello and Materials also accept non-benchmark arguments, including the capture test flags.
    static bool parsePostProcess(int argc, char* argv[], std::unique_ptr<SampleBenchmark>& benchmark);
    explicit SampleBenchmark(Options options) : _options{options} {}
    void configurePresentation(lug::Graphics::Vulkan::Renderer& renderer) const;
    void add(Scenario scenario);
    void addCullingPair(Scenario scenario);
    bool isPostProcess() const { return _options.postProcess; }
    bool isLights() const { return _options.lights; }
    bool usesTimings() const { return isShadows() || isPostProcess() || isLights(); }
    void configurePostProcess(lug::Graphics::Renderer::InitInfo& info) const;
    void addPostProcessPair(Scenario scenario);
    bool isInspector() const { return !_options.inspectorModes.empty(); }
    void addInspectorCases(Scenario scenario);
    bool isShadows() const { return _options.shadows != Shadows::None; }
    bool isFiltering() const { return _options.shadows == Shadows::Filtering; }
    bool isSampling() const { return _options.shadows == Shadows::Sampling; }
    bool isCascades() const { return _options.shadows == Shadows::Cascades || isSampling(); }
    void addShadowCases(Scenario scenario, lug::Graphics::Render::Light& sun, float maxDistance);
    bool start(lug::Graphics::Vulkan::Renderer& renderer, const char* sample);
    // Returns false when the application should stop, including on an export error.
    bool tick(const lug::Graphics::RenderStats& stats, double elapsedMs);
    bool complete() const { return _index == _scenarios.size() && !_csv.fail(); }

private:
    bool prepare();
    bool advance(const lug::Graphics::RenderStats& stats, double elapsedMs);
    void drawInspector(const lug::Graphics::RenderStats& stats);
    bool finishScenario(const lug::Graphics::RenderStats& stats);
    bool writeResult(const lug::Graphics::RenderStats& stats);

    const Options _options;
    std::vector<Scenario> _scenarios;
    std::size_t _index{0};
    lug::Graphics::Vulkan::Renderer* _renderer{nullptr};
    uint32_t _width{0};
    uint32_t _height{0};
    double _queueBuildMs{0};
    std::ofstream _csv;
    std::string _metadata;

    uint64_t _lastFrame{0};
    bool _discardFirst{true};
    double _setupMs{0};
    double _warmupMs{0};
    unsigned _warmupFrames{0};
    double _measuredMs{0};
    std::vector<double> _times;
    std::vector<double> _lightTimes;
    ShadowBenchmark::Samples _samples;
    lug::Graphics::RenderStats _lastMeasured;
    std::size_t _drainRemaining{0};
    std::size_t _scenariosPerRun{0};
    RenderStatsOverlay _statsOverlay;
    ShadowMapOverlay _inspector;
    uint32_t _minSets{0};
    uint32_t _maxSets{0};
    uint32_t _maxPools{0};
    uint64_t _hits{0};
    uint64_t _misses{0};
};
