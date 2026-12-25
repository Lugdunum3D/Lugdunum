#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/BloomSampler.hpp>

#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetCache {

BloomSampler::BloomSampler(Renderer& renderer) : DescriptorSetCache(renderer) {}

const DescriptorSet* BloomSampler::allocate(
    const API::GraphicsPipeline& pipeline,
    const ::lug::Graphics::Vulkan::API::ImageView& imageView,
    const ::lug::Graphics::Vulkan::API::Sampler& sampler
) {
    return allocateImage(pipeline.getLayout()->getDescriptorSetLayouts()[0], imageView, sampler);
}

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
