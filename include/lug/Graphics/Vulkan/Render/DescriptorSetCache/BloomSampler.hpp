#pragma once

#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/DescriptorSetCache.hpp>
#include <lug/Graphics/Vulkan/API/ImageView.hpp>
#include <lug/Graphics/Vulkan/API/Sampler.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetCache {

class LUG_GRAPHICS_API BloomSampler : public DescriptorSetCache {
public:
    BloomSampler(Renderer& renderer);

    BloomSampler(const BloomSampler&) = delete;
    BloomSampler(BloomSampler&&) = delete;

    BloomSampler& operator=(const BloomSampler&) = delete;
    BloomSampler& operator=(BloomSampler&&) = delete;

    ~BloomSampler() = default;

    const DescriptorSet* allocate(
        const API::GraphicsPipeline& pipeline,
        const ::lug::Graphics::Vulkan::API::ImageView& imageView,
        const ::lug::Graphics::Vulkan::API::Sampler& sampler
    );
};

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
