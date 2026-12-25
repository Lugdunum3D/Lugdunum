#pragma once

#include <utility>

#include <lug/Graphics/Vulkan/Render/DescriptorSetAllocator.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetPool {

class LUG_GRAPHICS_API DescriptorSet {
    friend class DescriptorSetPool;

public:
    DescriptorSet(size_t hash, DescriptorSetAllocator::Allocation&& allocation);

    DescriptorSet(const DescriptorSet&) = delete;
    DescriptorSet(DescriptorSet&&) = delete;

    DescriptorSet& operator=(const DescriptorSet&) = delete;
    DescriptorSet& operator=(DescriptorSet&&) = delete;

    ~DescriptorSet() = default;

    const API::DescriptorSet& getDescriptorSet() const;

    size_t getHash() const;

private:
    DescriptorSetAllocator::Allocation _allocation;
    const size_t _hash;
    uint32_t _referenceCount{1};
};

#include <lug/Graphics/Vulkan/Render/DescriptorSetPool/DescriptorSet.inl>

} // DescriptorSetPool
} // Render
} // Vulkan
} // Graphics
} // lug
