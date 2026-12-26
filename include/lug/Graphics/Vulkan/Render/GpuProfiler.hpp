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
public:
    struct LUG_GRAPHICS_API Clock {
        uint32_t validBits{0};
        float periodNs{0.f};

        bool supported() const;
        double milliseconds(uint64_t start, uint64_t end) const;
    };

    void init(const API::Device& device, uint32_t queueFamily, uint32_t imageCount);
    void destroy();

    // Only collect a submitted range, after the image's render fence and before resetting it.
    void collect(uint32_t image, RenderStats::Gpu& sample);
    void begin(const API::CommandBuffer& commands, uint32_t image, bool shadows);
    void beginScene(const API::CommandBuffer& commands, uint32_t image) const;
    void end(const API::CommandBuffer& commands, uint32_t image) const;
    void submitted(uint32_t image, uint64_t frameNumber);

private:
    struct Slot {
        uint64_t frameNumber{0};
        bool shadows{false};
    };

    Clock _clock;
    API::QueryPool _pool;
    std::vector<Slot> _slots;
};

} // Render
} // Vulkan
} // Graphics
} // lug
