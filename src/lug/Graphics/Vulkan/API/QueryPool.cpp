#include <lug/Graphics/Vulkan/API/QueryPool.hpp>

#include <lug/Graphics/Vulkan/API/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/API/Device.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace API {

QueryPool::~QueryPool() {
    destroy();
}

VkResult QueryPool::initTimestamps(const Device& device, uint32_t count) {
    destroy();
    VkQueryPoolCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    info.queryType = VK_QUERY_TYPE_TIMESTAMP;
    info.queryCount = count;
    VkQueryPool pool{};
    const auto result = vkCreateQueryPool(static_cast<VkDevice>(device), &info, nullptr, &pool);
    if (result == VK_SUCCESS) {
        _device = static_cast<VkDevice>(device);
        _pool = pool;
    }
    return result;
}

void QueryPool::destroy() {
    if (_pool) {
        vkDestroyQueryPool(_device, _pool, nullptr);
        _pool = VK_NULL_HANDLE;
        _device = VK_NULL_HANDLE;
    }
}

void QueryPool::reset(const CommandBuffer& commands, uint32_t first, uint32_t count) const {
    vkCmdResetQueryPool(static_cast<VkCommandBuffer>(commands), _pool, first, count);
}

void QueryPool::writeTimestamp(const CommandBuffer& commands, uint32_t index, VkPipelineStageFlagBits stage) const {
    vkCmdWriteTimestamp(static_cast<VkCommandBuffer>(commands), stage, _pool, index);
}

VkResult QueryPool::readTimestamps(uint32_t first, uint32_t count, uint64_t* ticks) const {
    // No WAIT_BIT. The caller has already waited for the normal render fence.
    return vkGetQueryPoolResults(_device, _pool, first, count, sizeof(*ticks) * count,
                                 ticks, sizeof(*ticks), VK_QUERY_RESULT_64_BIT);
}

} // API
} // Vulkan
} // Graphics
} // lug
