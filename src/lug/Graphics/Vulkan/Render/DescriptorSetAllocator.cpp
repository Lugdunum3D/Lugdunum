#include <lug/Graphics/Vulkan/Render/DescriptorSetAllocator.hpp>

#include <limits>

#include <lug/Graphics/Vulkan/API/Builder/DescriptorPool.hpp>
#include <lug/Graphics/Vulkan/API/Builder/DescriptorSet.hpp>
#include <lug/Graphics/Vulkan/API/Device.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

struct DescriptorSetAllocator::Pool {
    explicit Pool(DescriptorSetAllocator& owner) : allocator(owner) {}

    DescriptorSetAllocator& allocator;
    API::DescriptorPool handle;
    uint32_t used{0};
};

DescriptorSetAllocator::Allocation::~Allocation() {
    if (auto pool = _pool.lock()) {
        pool->allocator.free(*this);
    }
}

DescriptorSetAllocator::DescriptorSetAllocator(const API::Device& device, uint32_t setsPerPool) :
    _device(device), _setsPerPool(setsPerPool) {}

DescriptorSetAllocator::Allocation DescriptorSetAllocator::allocate(const API::DescriptorSetLayout& layout) {
    if (!_setsPerPool || layout.getDevice() != &_device) {
        LUG_LOG.error("DescriptorSetAllocator: Invalid pool capacity or layout device");
        return {};
    }

    Allocation allocation;
    auto tryAllocate = [&](const std::shared_ptr<Pool>& pool) {
        API::Builder::DescriptorSet builder(_device, pool->handle);
        builder.setDescriptorSetLayouts({static_cast<VkDescriptorSetLayout>(layout)});
        VkResult result{VK_SUCCESS};
        if (builder.build(allocation._set, &result)) {
            allocation._pool = pool;
            ++pool->used;
        }
        return result;
    };

    // Equal descriptor counts let us check capacity in sets, even on Vulkan 1.0.
    const auto& counts = layout.getDescriptorCounts();
    auto& pools = _pools[counts];
    for (const auto& pool : pools) {
        if (pool->used == _setsPerPool) {
            continue;
        }
        const VkResult result = tryAllocate(pool);
        if (result == VK_SUCCESS) {
            return allocation;
        }
        if (result != VK_ERROR_FRAGMENTED_POOL && result != VK_ERROR_OUT_OF_POOL_MEMORY) {
            LUG_LOG.error("DescriptorSetAllocator: Can't allocate descriptor set: {}", result);
            return {};
        }
    }

    std::vector<VkDescriptorPoolSize> sizes;
    sizes.reserve(counts.size());
    for (const auto& count : counts) {
        if (count.second > std::numeric_limits<uint32_t>::max() / _setsPerPool) {
            LUG_LOG.error("DescriptorSetAllocator: Descriptor count exceeds pool capacity");
            return {};
        }
        sizes.push_back({count.first, count.second * _setsPerPool});
    }

    auto pool = std::make_shared<Pool>(*this);
    API::Builder::DescriptorPool builder(_device);
    builder.setFlags(VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT);
    builder.setMaxSets(_setsPerPool);
    builder.setPoolSizes(sizes);

    VkResult result{VK_SUCCESS};
    if (!builder.build(pool->handle, &result)) {
        LUG_LOG.error("DescriptorSetAllocator: Can't create descriptor pool: {}", result);
        return {};
    }

    // Only publish a new pool once the first allocation has succeeded.
    result = tryAllocate(pool);
    if (result != VK_SUCCESS) {
        LUG_LOG.error("DescriptorSetAllocator: Can't allocate from a new pool: {}", result);
        return {};
    }
    pools.push_back(pool);
    return allocation;
}

bool DescriptorSetAllocator::free(Allocation& allocation) {
    auto pool = allocation._pool.lock();
    if (!pool || &pool->allocator != this) {
        return false;
    }

    const VkDescriptorSet set = static_cast<VkDescriptorSet>(allocation._set);
    const VkResult result = vkFreeDescriptorSets(static_cast<VkDevice>(_device), static_cast<VkDescriptorPool>(pool->handle), 1, &set);
    if (result != VK_SUCCESS) {
        LUG_LOG.error("DescriptorSetAllocator: Can't free descriptor set: {}", result);
        return false;
    }

    --pool->used;
    allocation._set.destroy();
    allocation._pool.reset();
    return true;
}

RenderStats::Resources DescriptorSetAllocator::getStats() const {
    RenderStats::Resources stats{};
    for (const auto& group : _pools) {
        for (const auto& pool : group.second) {
            ++stats.descriptorPools;
            stats.descriptorSets += pool->used;
            stats.descriptorSetCapacity += _setsPerPool;
        }
    }
    return stats;
}

void DescriptorSetAllocator::destroy() {
    _pools.clear();
}

} // Render
} // Vulkan
} // Graphics
} // lug
