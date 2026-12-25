#pragma once

#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/DescriptorSetCache.hpp>
#include <lug/Graphics/Vulkan/Render/Texture.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetCache {

class LUG_GRAPHICS_API MaterialTextures : public DescriptorSetCache {
public:
    MaterialTextures(Renderer& renderer);

    MaterialTextures(const MaterialTextures&) = delete;
    MaterialTextures(MaterialTextures&&) = delete;

    MaterialTextures& operator=(const MaterialTextures&) = delete;
    MaterialTextures& operator=(MaterialTextures&&) = delete;

    ~MaterialTextures() = default;

    const DescriptorSet* allocate(const API::GraphicsPipeline& pipeline, const std::vector<const ::lug::Graphics::Vulkan::Render::Texture*>& textures);
};

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
