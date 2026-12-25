#pragma once

#include <utility>

#include <lug/Graphics/Vulkan/Render/DescriptorSetAllocator.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetCache {

struct DescriptorSetKey;

class LUG_GRAPHICS_API DescriptorSet {
    friend class DescriptorSetCache;

public:
    explicit DescriptorSet(DescriptorSetAllocator::Allocation&& allocation);

    DescriptorSet(const DescriptorSet&) = delete;
    DescriptorSet(DescriptorSet&&) = delete;

    DescriptorSet& operator=(const DescriptorSet&) = delete;
    DescriptorSet& operator=(DescriptorSet&&) = delete;

    ~DescriptorSet() = default;

    const API::DescriptorSet& getDescriptorSet() const;

private:
    DescriptorSetAllocator::Allocation _allocation;
    const DescriptorSetKey* _key{nullptr}; // Owned by the same map node as this set.
    uint32_t _referenceCount{1};
};

#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/DescriptorSet.inl>

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
