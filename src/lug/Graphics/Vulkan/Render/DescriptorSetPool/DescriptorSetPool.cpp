#include <lug/Graphics/Vulkan/Render/DescriptorSetPool/DescriptorSetPool.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetPool {

DescriptorSetPool::DescriptorSetPool(Renderer& renderer) : _renderer(renderer) {}

std::tuple<bool, const DescriptorSet*> DescriptorSetPool::allocate(size_t hash, const API::DescriptorSetLayout& descriptorSetLayout) {
    auto it = _descriptorSetsInUse.find(hash);
    if (it != _descriptorSetsInUse.end()) {
        ++it->second._referenceCount;
        return std::make_tuple(false, &it->second);
    }

    auto allocation = _renderer.getDescriptorSetAllocator().allocate(descriptorSetLayout);
    if (!allocation) {
        return std::make_tuple(false, nullptr);
    }

    it = _descriptorSetsInUse.emplace(
        std::piecewise_construct,
        std::forward_as_tuple(hash),
        std::forward_as_tuple(hash, std::move(allocation))
    ).first;
    return std::make_tuple(true, &it->second);
}

void DescriptorSetPool::free(const DescriptorSet* descriptorSet) {
    if (!descriptorSet) {
        return;
    }

    const auto it = _descriptorSetsInUse.find(descriptorSet->getHash());
    if (it != _descriptorSetsInUse.end() && &it->second == descriptorSet && --it->second._referenceCount == 0) {
        _descriptorSetsInUse.erase(it);
    }
}

} // DescriptorSetPool
} // Render
} // Vulkan
} // Graphics
} // lug
