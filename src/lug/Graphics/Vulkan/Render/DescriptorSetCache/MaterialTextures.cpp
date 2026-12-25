#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/MaterialTextures.hpp>

#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetCache {

MaterialTextures::MaterialTextures(Renderer& renderer) : DescriptorSetCache(renderer) {}

const DescriptorSet* MaterialTextures::allocate(const API::GraphicsPipeline& pipeline, const std::vector<const ::lug::Graphics::Vulkan::Render::Texture*>& textures) {
    std::vector<VkDescriptorImageInfo> images;
    images.reserve(textures.size());
    for (const auto* texture : textures) {
        images.push_back({
            static_cast<VkSampler>(texture->getSampler()),
            static_cast<VkImageView>(texture->getImageView()),
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
        });
    }
    return allocateImages(pipeline.getLayout()->getDescriptorSetLayouts()[3], std::move(images));
}

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
