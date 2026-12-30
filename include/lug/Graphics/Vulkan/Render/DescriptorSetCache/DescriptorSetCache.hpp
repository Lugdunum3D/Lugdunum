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

struct BufferBinding {
    VkDescriptorType type;
    VkDescriptorBufferInfo info;
};

// Consecutive bindings from zero: buffers followed by combined image samplers.
struct DescriptorSetKey {
    VkDescriptorSetLayout layout{VK_NULL_HANDLE};
    std::vector<BufferBinding> buffers;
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
    const DescriptorSet* allocateBuffers(const API::DescriptorSetLayout& layout,
                                         std::initializer_list<BufferBinding> buffers,
                                         std::initializer_list<VkDescriptorImageInfo> images = {});
    const DescriptorSet* allocateImage(const API::DescriptorSetLayout& layout, const API::ImageView& view, const API::Sampler& sampler);
    const DescriptorSet* allocateImages(const API::DescriptorSetLayout& layout, std::vector<VkDescriptorImageInfo> images);

    Renderer& _renderer;

private:
    const DescriptorSet* getOrCreate(const API::DescriptorSetLayout& layout);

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
