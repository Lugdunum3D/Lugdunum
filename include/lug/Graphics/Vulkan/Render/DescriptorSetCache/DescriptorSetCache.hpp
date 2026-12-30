#pragma once

#include <initializer_list>
#include <map>
#include <vector>

#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/DescriptorSet.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace API {
class ImageView;
class Sampler;
} // API

namespace Render {
namespace DescriptorSetCache {

// Consecutive bindings from zero: buffers followed by combined image samplers.
struct DescriptorSetKey {
    VkDescriptorSetLayout layout{VK_NULL_HANDLE};
    std::vector<VkDescriptorBufferInfo> buffers;
    std::vector<VkDescriptorImageInfo> images;

    bool operator<(const DescriptorSetKey& other) const;
};

class LUG_GRAPHICS_API DescriptorSetCache {
public:
    explicit DescriptorSetCache(Renderer& renderer);

    DescriptorSetCache(const DescriptorSetCache&) = delete;
    DescriptorSetCache(DescriptorSetCache&&) = delete;

    DescriptorSetCache& operator=(const DescriptorSetCache&) = delete;
    DescriptorSetCache& operator=(DescriptorSetCache&&) = delete;

    void free(const DescriptorSet* descriptorSet);

protected:
    const DescriptorSet* allocateBuffers(const API::DescriptorSetLayout& layout, std::initializer_list<VkDescriptorBufferInfo> buffers);
    const DescriptorSet* allocateStorageAndUniform(const API::DescriptorSetLayout& layout,
        VkDescriptorBufferInfo storage, VkDescriptorBufferInfo uniform, const VkDescriptorImageInfo& image);
    const DescriptorSet* allocateImage(const API::DescriptorSetLayout& layout, const API::ImageView& view, const API::Sampler& sampler);
    const DescriptorSet* allocateImages(const API::DescriptorSetLayout& layout, std::vector<VkDescriptorImageInfo> images);

    Renderer& _renderer;

private:
    const DescriptorSet* getOrCreate(const API::DescriptorSetLayout& layout,
                                     VkDescriptorType firstBufferType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC);

    // Reuse storage for common lookups while rendering views sequentially.
    DescriptorSetKey _lookup;

    // Map nodes keep pointers held by in-flight frames stable as the cache grows.
    std::map<DescriptorSetKey, DescriptorSet> _descriptorSetsInUse;
};

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
