#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/DescriptorSetCache.hpp>

#include <algorithm>
#include <functional>
#include <tuple>

#include <lug/Graphics/Vulkan/API/ImageView.hpp>
#include <lug/Graphics/Vulkan/API/Sampler.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetCache {

bool DescriptorSetKey::operator<(const DescriptorSetKey& other) const {
    if (layout != other.layout) {
        return std::less<VkDescriptorSetLayout>{}(layout, other.layout);
    }
    if (buffers.size() != other.buffers.size()) {
        return buffers.size() < other.buffers.size();
    }
    for (size_t i = 0; i < buffers.size(); ++i) {
        const auto& a = buffers[i];
        const auto& b = other.buffers[i];
        if (a.buffer != b.buffer) {
            return std::less<VkBuffer>{}(a.buffer, b.buffer);
        }
        if (a.offset != b.offset || a.range != b.range) {
            return std::tie(a.offset, a.range) < std::tie(b.offset, b.range);
        }
    }
    return std::lexicographical_compare(images.begin(), images.end(), other.images.begin(), other.images.end(),
        [](const VkDescriptorImageInfo& a, const VkDescriptorImageInfo& b) {
            if (a.imageView != b.imageView) {
                return std::less<VkImageView>{}(a.imageView, b.imageView);
            }
            if (a.sampler != b.sampler) {
                return std::less<VkSampler>{}(a.sampler, b.sampler);
            }
            return a.imageLayout < b.imageLayout;
        });
}

DescriptorSetCache::DescriptorSetCache(Renderer& renderer) : _renderer(renderer) {}

const DescriptorSet* DescriptorSetCache::allocateBuffers(const API::DescriptorSetLayout& layout, std::initializer_list<VkDescriptorBufferInfo> buffers) {
    _lookup.images.clear();
    _lookup.buffers = buffers;
    return getOrCreate(layout);
}

const DescriptorSet* DescriptorSetCache::allocateStorageAndUniform(const API::DescriptorSetLayout& layout,
    VkDescriptorBufferInfo storage, VkDescriptorBufferInfo uniform, const VkDescriptorImageInfo& image) {
    _lookup.buffers = {storage, uniform};
    _lookup.images = {image};
    return getOrCreate(layout, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
}

const DescriptorSet* DescriptorSetCache::allocateImage(const API::DescriptorSetLayout& layout, const API::ImageView& view, const API::Sampler& sampler) {
    _lookup.buffers.clear();
    _lookup.images = {{static_cast<VkSampler>(sampler), static_cast<VkImageView>(view), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
    return getOrCreate(layout);
}

const DescriptorSet* DescriptorSetCache::allocateImages(const API::DescriptorSetLayout& layout, std::vector<VkDescriptorImageInfo> images) {
    _lookup.buffers.clear();
    _lookup.images = std::move(images);
    return getOrCreate(layout);
}

const DescriptorSet* DescriptorSetCache::getOrCreate(const API::DescriptorSetLayout& layout, VkDescriptorType firstBufferType) {
    _lookup.layout = static_cast<VkDescriptorSetLayout>(layout);
    auto it = _descriptorSetsInUse.find(_lookup);
    if (it != _descriptorSetsInUse.end()) {
        ++_renderer.getCurrentFrameStats().descriptorCacheHits;
        ++it->second._referenceCount;
        return &it->second;
    }

    ++_renderer.getCurrentFrameStats().descriptorCacheMisses;
    auto allocation = _renderer.getDescriptorSetAllocator().allocate(layout);
    if (!allocation) {
        return nullptr;
    }

    // The layout in the key fixes the binding types. Only binding zero may be storage.
    const auto& set = allocation.getDescriptorSet();
    for (uint32_t i = 0; i < _lookup.buffers.size(); ++i) {
        set.updateBuffers(i, 0, i == 0 ? firstBufferType : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, {_lookup.buffers[i]});
    }
    if (!_lookup.images.empty()) {
        set.updateImages(static_cast<uint32_t>(_lookup.buffers.size()), 0,
                         VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, _lookup.images);
    }

    it = _descriptorSetsInUse.emplace(
        std::piecewise_construct,
        std::forward_as_tuple(_lookup),
        std::forward_as_tuple(std::move(allocation))
    ).first;
    it->second._key = &it->first;
    return &it->second;
}

void DescriptorSetCache::free(const DescriptorSet* descriptorSet) {
    if (!descriptorSet || !descriptorSet->_key) {
        return;
    }

    const auto it = _descriptorSetsInUse.find(*descriptorSet->_key);
    if (it != _descriptorSetsInUse.end() && &it->second == descriptorSet && --it->second._referenceCount == 0) {
        _descriptorSetsInUse.erase(it);
    }
}

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
