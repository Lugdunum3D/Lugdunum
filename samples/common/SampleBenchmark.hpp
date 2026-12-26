#pragma once

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <functional>
#include <string>
#include <vector>
#include <lug/Graphics/RenderStats.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
class Renderer;
}
}
}

class SampleBenchmark {
public:
    struct Options {
        bool quick{false};
        bool vsync{false};
        bool culling{false};
    };

    struct Scenario {
        const char* view;
        bool culling;
        std::function<bool()> configure;
        // Keep the existing Stress CSV columns. Sponza leaves the grid fields empty.
        std::size_t gridSide{0};
        const char* mode{""};
        bool bloom{false};
    };

    static bool parseOptions(int argc, char* argv[], Options& options);
    explicit SampleBenchmark(Options options) : _options{options} {}
    void configurePresentation(lug::Graphics::Vulkan::Renderer& renderer) const;
    void add(Scenario scenario);
    void addCullingPair(Scenario scenario);
    bool start(lug::Graphics::Vulkan::Renderer& renderer, const char* sample);
    // Returns false when the application should stop, including on an export error.
    bool tick(const lug::Graphics::RenderStats& stats, double elapsedMs);
    bool complete() const { return _index == _scenarios.size() && !_csv.fail(); }

private:
    bool prepare();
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
    uint64_t _hits{0};
    uint64_t _misses{0};
};
