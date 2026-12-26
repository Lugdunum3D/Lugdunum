#include <lug/Graphics/Vulkan/Render/GpuProfiler.hpp>

#include <cmath>
#include <lug/Graphics/Vulkan/API/Device.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

namespace {
enum Timestamp : uint32_t { ShadowStart, ShadowEnd, SceneStart, SceneEnd, Count };
}

bool GpuProfiler::Clock::supported() const {
    return validBits >= 36 && validBits <= 64 && periodNs > 0.f && std::isfinite(periodNs);
}

double GpuProfiler::Clock::milliseconds(uint64_t start, uint64_t end) const {
    // Subtract before converting to double. Timestamps can wrap even during a single pass.
    if (!supported()) {
        return 0.0;
    }
    const uint64_t mask = UINT64_MAX >> (64 - validBits);
    return static_cast<double>((end - start) & mask) * periodNs / 1.0e6;
}

void GpuProfiler::init(const API::Device& device, uint32_t queueFamily, uint32_t imageCount) {
    destroy();
    const auto& gpu = *device.getPhysicalDeviceInfo();
    _clock = {gpu.queueFamilies[queueFamily].timestampValidBits, gpu.properties.limits.timestampPeriod};
    if (!_clock.supported()) {
        LUG_LOG.warn("GpuProfiler: timestamps unavailable on this graphics queue");
        return;
    }
    const auto result = _pool.initTimestamps(device, imageCount * Count);
    if (result != VK_SUCCESS) {
        LUG_LOG.warn("GpuProfiler: disabling timestamps, query pool creation failed: {}", result);
        return;
    }
    _slots.resize(imageCount);
}

void GpuProfiler::destroy() {
    _slots.clear();
    _pool.destroy();
}

void GpuProfiler::collect(uint32_t image, RenderStats::Gpu& sample) {
    if (_slots.empty()) {
        return;
    }
    const Slot previous = _slots[image];
    _slots[image] = {};
    if (!previous.frameNumber || previous.frameNumber != sample.frameNumber) {
        return;
    }

    // Frames without shadows only wrote the scene pair. Never poll unwritten queries.
    const uint32_t first = previous.shadows ? ShadowStart : SceneStart;
    uint64_t ticks[Count]{};
    const auto result = _pool.readTimestamps(image * Count + first, Count - first, ticks + first);
    if (result != VK_SUCCESS) {
        if (result != VK_NOT_READY) {
            LUG_LOG.warn("GpuProfiler: skipping sample, timestamp read failed: {}", result);
        }
        return;
    }

    ++sample.viewCount;
    if (previous.shadows) {
        ++sample.shadowPasses;
        sample.shadowMs += _clock.milliseconds(ticks[ShadowStart], ticks[ShadowEnd]);
    }
    sample.sceneMs += _clock.milliseconds(ticks[SceneStart], ticks[SceneEnd]);
    // TOP of the main pass may overlap BOTTOM of the shadow pass. Time the span directly.
    sample.forwardMs += _clock.milliseconds(ticks[first], ticks[SceneEnd]);
}

void GpuProfiler::begin(const API::CommandBuffer& commands, uint32_t image, bool shadows) {
    if (_slots.empty()) {
        return;
    }
    _slots[image].shadows = shadows;
    const auto base = image * Count;
    _pool.reset(commands, base, Count);
    if (shadows) {
        _pool.writeTimestamp(commands, base + ShadowStart, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT);
    }
}

void GpuProfiler::beginScene(const API::CommandBuffer& commands, uint32_t image) const {
    if (_slots.empty()) {
        return;
    }
    const auto base = image * Count;
    if (_slots[image].shadows) {
        _pool.writeTimestamp(commands, base + ShadowEnd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    }
    _pool.writeTimestamp(commands, base + SceneStart, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT);
}

void GpuProfiler::end(const API::CommandBuffer& commands, uint32_t image) const {
    if (!_slots.empty()) {
        _pool.writeTimestamp(commands, image * Count + SceneEnd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    }
}

void GpuProfiler::submitted(uint32_t image, uint64_t frameNumber) {
    if (!_slots.empty()) {
        _slots[image].frameNumber = frameNumber;
    }
}

} // Render
} // Vulkan
} // Graphics
} // lug
