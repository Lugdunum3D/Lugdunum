#pragma once

#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/DescriptorSetCache.hpp>
#include <lug/Graphics/Vulkan/Render/Texture.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetCache {

class LUG_GRAPHICS_API GuiTexture : public DescriptorSetCache {
public:
    GuiTexture(Renderer& renderer);

    GuiTexture(const GuiTexture&) = delete;
    GuiTexture(GuiTexture&&) = delete;

    GuiTexture& operator=(const GuiTexture&) = delete;
    GuiTexture& operator=(GuiTexture&&) = delete;

    ~GuiTexture() = default;

    const DescriptorSet* allocate(const API::GraphicsPipeline& pipeline, VkDescriptorImageInfo image) {
        return allocateImages(pipeline.getLayout()->getDescriptorSetLayouts()[0], {image});
    }

    const DescriptorSet* allocate(const API::GraphicsPipeline& pipeline, const API::ImageView& view, const API::Sampler& sampler);
};

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
