#include "Benchmark.hpp"
#include "StressRevision.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <locale>
#include <sstream>
#include <utility>
#include <lug/Graphics/Vulkan/API/RTTI/Enum.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>
#if defined(LUG_SYSTEM_WINDOWS)
#include <direct.h>
#else
#include <sys/stat.h>
#endif

namespace stress {
namespace {

std::string outputPath() {
    const auto now = std::chrono::system_clock::now();
    const auto seconds = std::chrono::system_clock::to_time_t(now);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
    std::tm local{};
#if defined(LUG_SYSTEM_WINDOWS)
    if (_mkdir("benchmarks") != 0 && errno != EEXIST) {
        return {};
    }
    localtime_s(&local, &seconds);
#else
    if (mkdir("benchmarks", 0755) != 0 && errno != EEXIST) {
        return {};
    }
    localtime_r(&seconds, &local);
#endif
    std::ostringstream path;
    path << "benchmarks/stress-" << std::put_time(&local, "%Y%m%d-%H%M%S")
         << '-' << std::setfill('0') << std::setw(3) << ms % 1000 << ".csv";
    return path.str();
}

std::string metadata(lug::Graphics::Vulkan::Renderer& renderer, bool vsyncRequested) {
    const auto& device = *renderer.getPhysicalDeviceInfo();
    const auto& supported = device.swapchain.presentModes;
    // The swapchain builder selects the first supported preference.
    const char* presentMode = "unknown";
    for (const auto mode : renderer.getPreferences().swapchain.presentModes) {
        if (std::find(supported.begin(), supported.end(), mode) != supported.end()) {
            presentMode = lug::Graphics::Vulkan::API::RTTI::toStr(mode);
            if (!vsyncRequested && mode == VK_PRESENT_MODE_FIFO_KHR) {
                LUG_LOG.warn("Benchmark: IMMEDIATE unavailable on this surface, falling back to FIFO (VSync on)");
            }
            break;
        }
    }

    const auto* window = static_cast<lug::Graphics::Vulkan::Render::Window*>(renderer.getWindow());
    const auto extent = window->getSwapchain().getExtent();
    std::ostringstream row;
    row.imbue(std::locale::classic());
    row << STRESS_REVISION << ',' << STRESS_BUILD_TYPE << ','
        << std::quoted(device.properties.deviceName, '"', '"') << ',' << device.properties.driverVersion << ','
        << (vsyncRequested ? 1 : 0) << ',' << presentMode << ',' << extent.width << ',' << extent.height << ','
        << (1u << static_cast<unsigned>(renderer.getAntialiasing()));
    return row.str();
}

} // namespace

Benchmark::Benchmark(Options options) : _options{options} {
    for (std::size_t preset = 0; preset < gridSizes.size(); ++preset) {
        for (auto mode : {MaterialMode::Shared, MaterialMode::UniqueMaterials, MaterialMode::UniqueTextures}) {
            _scenarios.push_back({preset, mode, false});
            _scenarios.push_back({preset, mode, true});
        }
    }
}

void Benchmark::configurePresentation(lug::Graphics::Vulkan::Renderer& renderer) const {
    auto& modes = renderer.getPreferences().swapchain.presentModes;
    modes.clear();
    if (!_options.vsync) {
        modes.push_back(VK_PRESENT_MODE_IMMEDIATE_KHR);
    }
    modes.push_back(VK_PRESENT_MODE_FIFO_KHR);
}

bool Benchmark::start(lug::Graphics::Vulkan::Renderer& renderer, Configure configure) {
    _configure = std::move(configure);
    _metadata = metadata(renderer, _options.vsync);
    const auto path = outputPath();
    if (path.empty()) {
        LUG_LOG.error("Benchmark: cannot create benchmarks directory");
        return false;
    }
    _csv.imbue(std::locale::classic());
    _csv.open(path);
    _csv << "profile,revision,build_type,gpu,driver_version_raw,vsync_requested,present_mode,width,height,msaa,"
            "scenario,grid_side,helmets,mode,bloom,setup_ms,warmup_frames,warmup_ms,frames,measured_ms,"
            "fps,mean_ms,median_ms,p95_ms,p99_ms,max_ms,draw_calls,scene_draw_calls,skybox_draw_calls,"
            "post_process_draw_calls,gui_draw_calls,triangles,descriptor_sets,descriptor_pools,"
            "descriptor_capacity,cache_hits,cache_misses,cache_hit_pct\n"
         << std::fixed << std::setprecision(4) << std::flush;
    if (!_csv) {
        LUG_LOG.error("Benchmark: cannot write {}", path);
        return false;
    }
    LUG_LOG.info("Benchmark: {} scenarios, output {}", _scenarios.size(), path);
    _times.reserve(1024);
    return prepare();
}

bool Benchmark::prepare() {
    const auto& scenario = _scenarios[_index];
    const auto side = gridSizes[scenario.preset];
    LUG_LOG.info("Benchmark [{}/{}] {}x{}, {}, bloom {}", _index + 1, _scenarios.size(), side, side,
                 modeNames[static_cast<int>(scenario.mode)], scenario.bloom ? "on" : "off");

    const auto start = std::chrono::steady_clock::now();
    if (!_configure(scenario)) {
        LUG_LOG.error("Benchmark: failed to configure scenario {}", _index + 1);
        return false;
    }
    _setupMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    _discardFirst = true;
    _warmupFrames = 0;
    _warmupMs = _measuredMs = 0;
    _times.clear();
    _hits = _misses = 0;
    return true;
}

bool Benchmark::tick(const lug::Graphics::RenderStats& stats, double elapsedMs) {
    if (stats.frame.frameNumber == _lastFrame) {
        return true;
    }
    _lastFrame = stats.frame.frameNumber;

    // The first interval may include the previous CSV write and all scene setup.
    if (_discardFirst) {
        _discardFirst = false;
        return true;
    }
    if (_warmupFrames < 5 || _warmupMs < (_options.quick ? 250.0 : 3000.0)) {
        ++_warmupFrames;
        _warmupMs += elapsedMs;
        return true;
    }

    _times.push_back(elapsedMs);
    _measuredMs += elapsedMs;
    _hits += stats.frame.descriptorCacheHits;
    _misses += stats.frame.descriptorCacheMisses;
    if (_times.size() < 10 || _measuredMs < (_options.quick ? 1000.0 : 10000.0)) {
        return true;
    }
    if (!writeResult(stats)) {
        return false;
    }
    if (++_index == _scenarios.size()) {
        _csv.close();
        if (_csv.fail()) {
            LUG_LOG.error("Benchmark: failed to close CSV");
        } else {
            LUG_LOG.info("Benchmark complete: {} scenarios", _index);
        }
        return false;
    }
    return prepare();
}

bool Benchmark::writeResult(const lug::Graphics::RenderStats& stats) {
    const auto& scenario = _scenarios[_index];
    const auto side = gridSizes[scenario.preset];
    const auto& frame = stats.frame;
    const auto& resources = stats.resources;
    std::sort(_times.begin(), _times.end());
    const auto n = _times.size();
    const double mean = _measuredMs / n;
    const double median = (_times[(n - 1) / 2] + _times[n / 2]) * 0.5;
    // Nearest rank, including for the short quick runs.
    const auto percentile = [&](std::size_t p) { return _times[(p * n - 1) / 100]; };

    // Geometry and resource counts describe the last measured frame. Cache totals span the run.
    _csv << (_options.quick ? "quick" : "full") << ',' << _metadata << ',' << _index + 1 << ',' << side << ','
         << side * side << ',' << modeNames[static_cast<int>(scenario.mode)] << ',' << (scenario.bloom ? 1 : 0)
         << ',' << _setupMs << ',' << _warmupFrames << ',' << _warmupMs << ',' << n << ',' << _measuredMs
         << ',' << 1000.0 / mean << ',' << mean << ',' << median << ',' << percentile(95) << ',' << percentile(99)
         << ',' << _times.back() << ',' << frame.drawCalls << ',' << frame.sceneDrawCalls << ','
         << frame.skyBoxDrawCalls << ',' << frame.postProcessDrawCalls << ',' << frame.guiDrawCalls
         << ',' << frame.triangles << ',' << resources.descriptorSets << ',' << resources.descriptorPools
         << ',' << resources.descriptorSetCapacity << ',' << _hits << ',' << _misses << ',';
    if (_hits + _misses > 0) {
        _csv << 100.0 * _hits / (_hits + _misses);
    }
    _csv << '\n' << std::flush;
    if (!_csv) {
        LUG_LOG.error("Benchmark: CSV write failed for scenario {}", _index + 1);
        return false;
    }
    LUG_LOG.info("Benchmark: {} frames, {:.1f} FPS, mean {:.2f} ms, p99 {:.2f} ms",
                 n, 1000.0 / mean, mean, percentile(99));
    return true;
}

} // namespace stress
