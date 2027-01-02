#include <lug/Graphics/Vulkan/Render/GpuProfiler.hpp>

#include <cmath>
#include <lug/Graphics/Vulkan/API/Device.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

namespace {
constexpr uint32_t Count = GpuProfiler::Layout{true, true, true}.count();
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
    if (!imageCount || imageCount > UINT32_MAX / Count) {
        return;
    }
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

void GpuProfiler::discardPendingSamples() {
    for (auto& slot : _slots) {
        slot = {};
    }
}

void GpuProfiler::collect(uint32_t image, RenderStats::Gpu& sample) {
    if (image >= _slots.size()) {
        return;
    }
    const Slot previous = _slots[image];
    _slots[image] = {};
    if (!previous.frameNumber || previous.frameNumber != sample.frameNumber) {
        return;
    }

    uint64_t ticks[Count]{};
    const auto result = _pool.readTimestamps(image * Count, previous.layout.count(), ticks);
    if (result != VK_SUCCESS) {
        if (result != VK_NOT_READY) {
            LUG_LOG.warn("GpuProfiler: skipping sample, timestamp read failed: {}", result);
        }
        return;
    }
    previous.layout.accumulate(_clock, ticks, sample);
}

void GpuProfiler::Layout::accumulate(const Clock& clock, const uint64_t* ticks, RenderStats::Gpu& sample) const {
    const auto elapsed = [&](uint32_t start, uint32_t end) {
        return clock.milliseconds(ticks[start], ticks[end]);
    };
    ++sample.viewCount;
    if (shadows) {
        ++sample.shadowPasses;
        sample.shadowMs += elapsed(0, 1);
    }
    sample.geometryMs += elapsed(sceneStart(), geometryEnd());
    if (resolve) {
        ++sample.resolvePasses;
        sample.resolveMs += elapsed(geometryEnd(), sceneEnd());
    }
    if (upscale) {
        ++sample.upscalePasses;
        sample.upscaleMs += elapsed(geometryEnd(), sceneEnd());
    }
    if (bloom) {
        // The semaphore chain orders the glow copy, blur and blend between these
        // two graphics timestamps. Never compare clocks from different queues.
        ++sample.bloomPasses;
        sample.bloomMs += elapsed(sceneEnd(), toneStart());
    }
    sample.toneMappingMs += elapsed(toneStart(), toneEnd());
    sample.sceneMs += elapsed(sceneStart(), sceneEnd());
    // TOP of the main pass may overlap BOTTOM of the shadow pass.
    sample.forwardMs += elapsed(0, sceneEnd());
    sample.viewMs += elapsed(0, toneEnd());
}

void GpuProfiler::begin(const API::CommandBuffer& commands, uint32_t image, Layout layout) {
    if (image >= _slots.size()) {
        return;
    }
    _slots[image] = {0, layout};
    const auto base = image * Count;
    _pool.reset(commands, base, layout.count());
    if (layout.shadows) {
        _pool.writeTimestamp(commands, base, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT);
    }
}

void GpuProfiler::beginScene(const API::CommandBuffer& commands, uint32_t image) const {
    if (image >= _slots.size()) {
        return;
    }
    const auto base = image * Count;
    const auto& layout = _slots[image].layout;
    if (layout.shadows) {
        _pool.writeTimestamp(commands, base + 1, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    }
    _pool.writeTimestamp(commands, base + layout.sceneStart(), VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT);
}

void GpuProfiler::endGeometry(const API::CommandBuffer& commands, uint32_t image) const {
    if (image < _slots.size()) {
        _pool.writeTimestamp(commands, image * Count + _slots[image].layout.geometryEnd(), VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    }
}

void GpuProfiler::endResolve(const API::CommandBuffer& commands, uint32_t image) const {
    if (image < _slots.size() && (_slots[image].layout.resolve || _slots[image].layout.upscale)) {
        _pool.writeTimestamp(commands, image * Count + _slots[image].layout.sceneEnd(), VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    }
}

void GpuProfiler::beginToneMapping(const API::CommandBuffer& commands, uint32_t image) const {
    if (image < _slots.size()) {
        _pool.writeTimestamp(commands, image * Count + _slots[image].layout.toneStart(), VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT);
    }
}

void GpuProfiler::endToneMapping(const API::CommandBuffer& commands, uint32_t image) const {
    if (image < _slots.size()) {
        _pool.writeTimestamp(commands, image * Count + _slots[image].layout.toneEnd(), VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    }
}

void GpuProfiler::submitted(uint32_t image, uint64_t frameNumber) {
    if (image < _slots.size()) {
        _slots[image].frameNumber = frameNumber;
    }
}

} // Render
} // Vulkan
} // Graphics
} // lug
