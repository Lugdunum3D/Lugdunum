#pragma once

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>
#include <lug/Graphics/Vulkan/API/Queue.hpp>
#include <lug/Graphics/Vulkan/Render/GpuProfiler.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace {

// Both sample fixtures use a single Forward view. Keep an independent history
// keyed by the actual acquired image, since presentation order is not guaranteed.
class GpuProfilerProbe {
    using Window = lug::Graphics::Vulkan::Render::Window;
    using Renderer = lug::Graphics::Vulkan::Renderer;
    using Gpu = lug::Graphics::RenderStats::Gpu;
    static constexpr uint32_t stride = 7;

    struct Submission {
        uint64_t number{};
        bool shadows{}, resolve{}, bloom{}, capture{};
        uint32_t count() const { return 4 + 2 * shadows + resolve; }
    };

public:
    static bool supported(const Renderer& renderer) {
        const auto& device = renderer.getDevice();
        const auto family = device.getQueue("queue_graphics")->getQueueFamily()->getIdx();
        const auto& gpu = *device.getPhysicalDeviceInfo();
        return lug::Graphics::Vulkan::Render::GpuProfiler::Clock{
            gpu.queueFamilies[family].timestampValidBits, gpu.properties.limits.timestampPeriod}.supported();
    }

    GpuProfilerProbe(const Renderer& renderer, const Window& window)
        : _renderer(renderer), _window(window), _enabled(renderer.getInfo().gpuProfiling),
          _history(window.getSwapchain().getImages().size()) {
        // Device entry points become available during sample initialization.
        // Discover the initial pool on first use and observe every replacement.
        active = this;
        vkCreateQueryPool = create;
        vkDestroyQueryPool = destroy;
        vkCmdResetQueryPool = reset;
        vkCmdWriteTimestamp = write;
        vkGetQueryPoolResults = read;
    }

    GpuProfilerProbe(const GpuProfilerProbe&) = delete;
    GpuProfilerProbe& operator=(const GpuProfilerProbe&) = delete;
    ~GpuProfilerProbe() {
        vkCreateQueryPool = originalCreate;
        vkDestroyQueryPool = originalDestroy;
        vkCmdResetQueryPool = originalReset;
        vkCmdWriteTimestamp = originalWrite;
        vkGetQueryPoolResults = originalRead;
        active = nullptr;
    }

    void recreated() {
        const auto count = _window.getSwapchain().getImages().size();
        if (_enabled && count != _history.size()) ++_replacements;
        require(_valid && _created == _replacements && _destroyed == _replacements,
                "unexpected timestamp pool lifetime");
        require(!_enabled || (_pool && _capacity == count * stride), "incorrect query capacity");
        _retired += pending();
        _history.assign(count, {});
        ++_generations;
    }

    void presented(bool capture = false) {
        const auto& frame = _renderer.getRenderStats().frame;
        const auto& images = _window.getSwapchain().getImages();
        const auto image = static_cast<size_t>(&_window.getCurrentImage() - images.data());
        require(_valid && image < _history.size() && images.size() == _history.size(), "invalid query range or image");
        require(frame.frameNumber == _frames + 1, "discontinuous presented frame");
        ++_frames;
        auto& previous = _history[image];
        const Submission current{frame.frameNumber, frame.shadowLayers != 0,
            _renderer.getAntialiasing() != lug::Graphics::Renderer::Antialiasing::NoAA,
            frame.postProcessDrawCalls > 1, capture};
        const auto& gpu = frame.gpu;
        if (_enabled) {
            require(_resetCount == 1 && _base == image * stride && _range == current.count() &&
                    _written == _range, "wrong timestamp range for the current passes");
            ++_resets;
            _writes += _written;
            if (capture) ++_captures;
        } else {
            require(!_resetCount && !_written && !_created && !_destroyed, "profiling disabled but queries recorded");
        }
        if (_enabled && previous.number && !previous.capture) {
            require(_readCount == 1 && _readBase == image * stride && _readRange == previous.count(),
                    "wrong timestamp range for the previous submission");
            require(gpu.frameNumber == previous.number && gpu.viewCount == 1, "stale, duplicate or missing sample");
            require(gpu.shadowPasses == (previous.shadows ? 1u : 0u) &&
                    gpu.resolvePasses == (previous.resolve ? 1u : 0u) &&
                    gpu.bloomPasses == (previous.bloom ? 1u : 0u), "wrong passes in GPU sample");
            for (double ms : {gpu.shadowMs, gpu.geometryMs, gpu.resolveMs, gpu.sceneMs, gpu.forwardMs,
                              gpu.bloomMs, gpu.toneMappingMs, gpu.viewMs}) {
                require(std::isfinite(ms) && ms >= 0. && ms <= gpu.viewMs, "invalid GPU duration");
            }
            require(gpu.forwardMs > 0. && gpu.sceneMs <= gpu.forwardMs &&
                    std::abs(gpu.sceneMs - gpu.geometryMs - gpu.resolveMs) < 1.e-6 &&
                    (previous.shadows || !gpu.shadowMs) && (previous.resolve || !gpu.resolveMs) &&
                    (previous.bloom || !gpu.bloomMs), "inconsistent GPU spans");
            ++_reads;
            _layouts |= 1u << (4 * previous.shadows + 2 * previous.resolve + previous.bloom);
        } else {
            require(!_readCount && !gpu.frameNumber && !gpu.viewCount && !gpu.viewMs, "unexpected GPU sample");
            if (_enabled && previous.capture) ++_excluded;
        }
        if (_enabled) previous = current;
        _resetCount = _written = _readCount = 0;
    }

    void report() const {
        require(_valid && (!_enabled || _reads), "no valid GPU measurements");
        require(_resets == _reads + _captures + _retired + pending(), "unaccounted GPU frame");
        require(!_captures || _excluded, "no captured image reused");
        std::cout << "Profiler enabled=" << _enabled << " frames=" << _frames << " replacements=" << _replacements
                  << " recreations=" << _generations << " resets=" << _resets << " writes=" << _writes
                  << " reads=" << _reads << " captures=" << _captures << " retired=" << _retired
                  << " pending=" << pending() << " layouts=" << _layouts << '\n';
    }

private:
    uint32_t pending() const {
        return static_cast<uint32_t>(std::count_if(_history.begin(), _history.end(), [](const Submission& entry) {
            return entry.number && !entry.capture;
        }));
    }

    static void require(bool condition, const char* message) {
        if (!condition) throw std::runtime_error(message);
    }

    static VKAPI_ATTR VkResult VKAPI_CALL create(VkDevice device, const VkQueryPoolCreateInfo* info,
                                                const VkAllocationCallbacks* allocator, VkQueryPool* pool) {
        auto& p = *active;
        p._valid &= !p._pool && info->queryType == VK_QUERY_TYPE_TIMESTAMP;
        const auto result = p.originalCreate(device, info, allocator, pool);
        if (result == VK_SUCCESS) {
            p._pool = *pool;
            p._capacity = info->queryCount;
            ++p._created;
        }
        return result;
    }

    static VKAPI_ATTR void VKAPI_CALL destroy(VkDevice device, VkQueryPool pool, const VkAllocationCallbacks* allocator) {
        auto& p = *active;
        p._valid &= pool == p._pool;
        ++p._destroyed;
        p._pool = VK_NULL_HANDLE;
        p.originalDestroy(device, pool, allocator);
    }

    static VKAPI_ATTR void VKAPI_CALL reset(VkCommandBuffer cmd, VkQueryPool pool, uint32_t first, uint32_t count) {
        auto& p = *active;
        if (!p._frames && !p._pool) {
            p._pool = pool;
            p._capacity = static_cast<uint32_t>(p._history.size()) * stride;
        }
        p._valid &= pool == p._pool && first < p._capacity && count <= p._capacity - first;
        ++p._resetCount;
        p._base = first;
        p._range = count;
        p.originalReset(cmd, pool, first, count);
    }

    static VKAPI_ATTR void VKAPI_CALL write(VkCommandBuffer cmd, VkPipelineStageFlagBits stage,
                                           VkQueryPool pool, uint32_t query) {
        auto& p = *active;
        p._valid &= pool == p._pool && p._resetCount == 1 && query == p._base + p._written && p._written < p._range;
        ++p._written;
        p.originalWrite(cmd, stage, pool, query);
    }

    static VKAPI_ATTR VkResult VKAPI_CALL read(VkDevice device, VkQueryPool pool, uint32_t first, uint32_t count,
                                              size_t size, void* data, VkDeviceSize step, VkQueryResultFlags flags) {
        auto& p = *active;
        p._valid &= pool == p._pool && !p._resetCount && flags == VK_QUERY_RESULT_64_BIT &&
                    first < p._capacity && count <= p._capacity - first;
        ++p._readCount;
        p._readBase = first;
        p._readRange = count;
        return p.originalRead(device, pool, first, count, size, data, step, flags);
    }

    static GpuProfilerProbe* active;
    const PFN_vkCreateQueryPool originalCreate{vkCreateQueryPool};
    const PFN_vkDestroyQueryPool originalDestroy{vkDestroyQueryPool};
    const PFN_vkCmdResetQueryPool originalReset{vkCmdResetQueryPool};
    const PFN_vkCmdWriteTimestamp originalWrite{vkCmdWriteTimestamp};
    const PFN_vkGetQueryPoolResults originalRead{vkGetQueryPoolResults};

    const Renderer& _renderer;
    const Window& _window;
    const bool _enabled;
    std::vector<Submission> _history;
    VkQueryPool _pool{};
    bool _valid{true};
    uint32_t _capacity{}, _created{}, _destroyed{}, _replacements{}, _generations{};
    uint32_t _resetCount{}, _base{}, _range{}, _written{}, _readCount{}, _readBase{}, _readRange{};
    uint32_t _frames{}, _resets{}, _writes{}, _reads{}, _captures{}, _excluded{}, _retired{}, _layouts{};
};

GpuProfilerProbe* GpuProfilerProbe::active = nullptr;

} // namespace
