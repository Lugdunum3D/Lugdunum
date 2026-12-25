#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/GuiTexture.hpp>

#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetCache {

GuiTexture::GuiTexture(Renderer& renderer) : DescriptorSetCache(renderer) {}

const DescriptorSet* GuiTexture::allocate(const API::GraphicsPipeline& pipeline, const API::ImageView& view, const API::Sampler& sampler) {
    return allocateImage(pipeline.getLayout()->getDescriptorSetLayouts()[0], view, sampler);
}

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
