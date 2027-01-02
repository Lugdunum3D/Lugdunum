#pragma once

#include <vector>
#include <lug/Graphics/RenderStats.hpp>
#include <lug/Graphics/Vulkan/API/QueryPool.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

/// One graphics queue and one query range per swapchain image, owned by a Forward view.
class LUG_GRAPHICS_API GpuProfiler {
    friend struct GpuProfilerTest;

public:
    struct LUG_GRAPHICS_API Clock {
        uint32_t validBits{0};
        float periodNs{0.f};

        bool supported() const;
        double milliseconds(uint64_t start, uint64_t end) const;
    };

    // Optional passes are packed so a nonblocking read never touches an unwritten query.
    struct LUG_GRAPHICS_API Layout {
        bool shadows{false};
        bool resolve{false};
        bool bloom{false};
        bool upscale{false}; // Temporal reconstruction and MSAA resolve are mutually exclusive.

        constexpr uint32_t sceneStart() const { return shadows ? 2u : 0u; }
        constexpr uint32_t geometryEnd() const { return sceneStart() + 1; }
        constexpr uint32_t sceneEnd() const { return geometryEnd() + (resolve || upscale ? 1u : 0u); }
        constexpr uint32_t toneStart() const { return sceneEnd() + 1; }
        constexpr uint32_t toneEnd() const { return toneStart() + 1; }
        constexpr uint32_t count() const { return toneEnd() + 1; }

        void accumulate(const Clock& clock, const uint64_t* ticks, RenderStats::Gpu& sample) const;
    };

    // Replaces the pool. Previous submissions must have retired.
    void init(const API::Device& device, uint32_t queueFamily, uint32_t imageCount);
    void destroy();
    // Keep the query pool when replacing an equal number of images.
    void discardPendingSamples();

    // Only collect a submitted range, after the image's HDR fence and before resetting it.
    void collect(uint32_t image, RenderStats::Gpu& sample);
    void begin(const API::CommandBuffer& commands, uint32_t image, Layout layout);
    void beginScene(const API::CommandBuffer& commands, uint32_t image) const;
    void endGeometry(const API::CommandBuffer& commands, uint32_t image) const;
    void endResolve(const API::CommandBuffer& commands, uint32_t image) const;
    void beginToneMapping(const API::CommandBuffer& commands, uint32_t image) const;
    void endToneMapping(const API::CommandBuffer& commands, uint32_t image) const;
    void submitted(uint32_t image, uint64_t frameNumber);

private:
    struct Slot {
        uint64_t frameNumber{0};
        Layout layout;
    };

    Clock _clock;
    API::QueryPool _pool;
    std::vector<Slot> _slots;
};

} // Render
} // Vulkan
} // Graphics
} // lug
