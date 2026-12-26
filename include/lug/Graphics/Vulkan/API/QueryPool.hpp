#pragma once

#include <lug/Graphics/Export.hpp>
#include <lug/Graphics/Vulkan/Vulkan.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace API {

class Device;
class CommandBuffer;

/// Timestamp storage. The owner retires all submissions before destruction.
class LUG_GRAPHICS_API QueryPool {
public:
    QueryPool() = default;
    QueryPool(const QueryPool&) = delete;
    QueryPool& operator=(const QueryPool&) = delete;
    ~QueryPool();

    VkResult initTimestamps(const Device& device, uint32_t count);
    void destroy();

    void reset(const CommandBuffer& commands, uint32_t first, uint32_t count) const;
    void writeTimestamp(const CommandBuffer& commands, uint32_t index, VkPipelineStageFlagBits stage) const;
    VkResult readTimestamps(uint32_t first, uint32_t count, uint64_t* ticks) const;

private:
    VkDevice _device{VK_NULL_HANDLE};
    VkQueryPool _pool{VK_NULL_HANDLE};
};

} // API
} // Vulkan
} // Graphics
} // lug
