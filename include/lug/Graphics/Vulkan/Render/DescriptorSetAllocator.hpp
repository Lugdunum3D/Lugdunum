#pragma once

#include <map>
#include <memory>
#include <vector>

#include <lug/Graphics/RenderStats.hpp>
#include <lug/Graphics/Vulkan/API/DescriptorPool.hpp>
#include <lug/Graphics/Vulkan/API/DescriptorSet.hpp>
#include <lug/Graphics/Vulkan/API/DescriptorSetLayout.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

class LUG_GRAPHICS_API DescriptorSetAllocator {
    struct Pool;

public:
    // Keep an allocation alive until the GPU has finished using the set.
    class LUG_GRAPHICS_API Allocation {
        friend class DescriptorSetAllocator;

    public:
        Allocation() = default;
        Allocation(const Allocation&) = delete;
        Allocation(Allocation&&) = default;
        Allocation& operator=(const Allocation&) = delete;
        Allocation& operator=(Allocation&&) = delete;
        ~Allocation();

        explicit operator bool() const { return !_pool.expired(); }
        const API::DescriptorSet& getDescriptorSet() const { return _set; }

    private:
        API::DescriptorSet _set;
        std::weak_ptr<Pool> _pool;
    };

    explicit DescriptorSetAllocator(const API::Device& device, uint32_t setsPerPool = 32);
    DescriptorSetAllocator(const DescriptorSetAllocator&) = delete;
    DescriptorSetAllocator& operator=(const DescriptorSetAllocator&) = delete;

    Allocation allocate(const API::DescriptorSetLayout& layout);
    bool free(Allocation& allocation);
    RenderStats::Resources getStats() const;

    // Invalidate all allocations before destroying or replacing the device.
    void destroy();

private:
    const API::Device& _device;
    const uint32_t _setsPerPool;
    std::map<API::DescriptorSetLayout::DescriptorCounts, std::vector<std::shared_ptr<Pool>>> _pools;
};

} // Render
} // Vulkan
} // Graphics
} // lug
