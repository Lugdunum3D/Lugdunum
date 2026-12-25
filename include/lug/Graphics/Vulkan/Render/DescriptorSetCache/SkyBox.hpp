#pragma once

#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/DescriptorSetCache.hpp>
#include <lug/Graphics/Vulkan/Render/Texture.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetCache {

class LUG_GRAPHICS_API SkyBox : public DescriptorSetCache {
public:
    SkyBox(Renderer& renderer);

    SkyBox(const SkyBox&) = delete;
    SkyBox(SkyBox&&) = delete;

    SkyBox& operator=(const SkyBox&) = delete;
    SkyBox& operator=(SkyBox&&) = delete;

    ~SkyBox() = default;

    const DescriptorSet* allocate(const ::lug::Graphics::Vulkan::Render::Texture* skyBox);
};

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
