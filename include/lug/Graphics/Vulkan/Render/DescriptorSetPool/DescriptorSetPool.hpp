#pragma once

#include <map>
#include <tuple>

#include <lug/Graphics/Vulkan/Render/DescriptorSetPool/DescriptorSet.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetPool {

class LUG_GRAPHICS_API DescriptorSetPool {
public:
    explicit DescriptorSetPool(Renderer& renderer);

    DescriptorSetPool(const DescriptorSetPool&) = delete;
    DescriptorSetPool(DescriptorSetPool&&) = delete;

    DescriptorSetPool& operator=(const DescriptorSetPool&) = delete;
    DescriptorSetPool& operator=(DescriptorSetPool&&) = delete;

    std::tuple<bool, const DescriptorSet*> allocate(size_t hash, const API::DescriptorSetLayout& descriptorSetLayout);
    void free(const DescriptorSet* descriptorSet);

protected:
    Renderer& _renderer;

private:
    // Map nodes keep pointers held by in-flight frames stable as the cache grows.
    std::map<size_t, DescriptorSet> _descriptorSetsInUse;
};

} // DescriptorSetPool
} // Render
} // Vulkan
} // Graphics
} // lug
