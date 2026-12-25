#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/SkyBox.hpp>

#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace DescriptorSetCache {

SkyBox::SkyBox(Renderer& renderer) : DescriptorSetCache(renderer) {}

const DescriptorSet* SkyBox::allocate(const ::lug::Graphics::Vulkan::Render::Texture* skyBox) {
    return allocateImage(
        _renderer.getPipeline(Pipeline::getSkyboxBaseId())->getPipelineAPI().getLayout()->getDescriptorSetLayouts()[1],
        skyBox->getImageView(),
        skyBox->getSampler()
    );
}

} // DescriptorSetCache
} // Render
} // Vulkan
} // Graphics
} // lug
