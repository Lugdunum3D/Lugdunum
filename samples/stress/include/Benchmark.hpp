#pragma once

#include <array>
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

namespace stress {

constexpr std::array<std::size_t, 6> gridSizes{{1, 4, 8, 10, 20, 32}};
enum class MaterialMode { Shared, UniqueMaterials, UniqueTextures };
constexpr const char* modeNames[] = {"Shared Material", "Unique Materials", "Unique Textures"};

struct Scenario {
    std::size_t preset;
    MaterialMode mode;
    bool bloom;
};

class Benchmark {
public:
    using Configure = std::function<bool(const Scenario&)>;

    explicit Benchmark(bool quick);
    bool start(lug::Graphics::Vulkan::Renderer& renderer, Configure configure);
    // Returns false when the application should stop, including on an export error.
    bool tick(const lug::Graphics::RenderStats& stats, double elapsedMs);
    bool complete() const { return _index == _scenarios.size() && !_csv.fail(); }

private:
    bool prepare();
    bool writeResult(const lug::Graphics::RenderStats& stats);

    const bool _quick;
    std::vector<Scenario> _scenarios;
    std::size_t _index{0};
    Configure _configure;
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

} // namespace stress
