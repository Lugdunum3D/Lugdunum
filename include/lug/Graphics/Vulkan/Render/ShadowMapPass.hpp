#pragma once

#include <cstddef>
#include <memory>
#include <vector>

#include <lug/Graphics/Vulkan/API/DeviceMemory.hpp>
#include <lug/Graphics/Vulkan/API/Framebuffer.hpp>
#include <lug/Graphics/Vulkan/API/GraphicsPipeline.hpp>
#include <lug/Graphics/Vulkan/API/Image.hpp>
#include <lug/Graphics/Vulkan/API/ImageView.hpp>
#include <lug/Graphics/Vulkan/API/Sampler.hpp>

namespace lug {
namespace Graphics {

namespace Render {
class RenderScene;
struct ShadowCascade;
} // Render

namespace Vulkan {

class Renderer;

namespace API {
class CommandBuffer;
} // API

namespace Render {

/// One view's shadow targets. Their extent is independent of the window and MSAA.
class ShadowMapPass final {
public:
    static bool supportsComparison(const Renderer& renderer);
    static std::unique_ptr<ShadowMapPass> create(const Renderer& renderer, uint32_t resolution,
                                                  std::size_t frameCount, uint32_t layerCount = 1);

    /// Record the depth pass and return the number of draws after material filtering.
    uint32_t record(const API::CommandBuffer& commands, uint32_t frameIndex,
                    const ::lug::Graphics::Render::RenderScene& scene,
                    const ::lug::Graphics::Render::ShadowCascade& cascade) const;

    VkDescriptorImageInfo getRawDepth(uint32_t frameIndex) const;
    VkDescriptorImageInfo getLightingDepth(uint32_t frameIndex, bool pcf) const;

    ShadowMapPass(const ShadowMapPass&) = delete;
    ShadowMapPass& operator=(const ShadowMapPass&) = delete;

private:
    explicit ShadowMapPass(std::size_t frameCount) : _frames(frameCount) {}

    bool initPipeline(const Renderer& renderer, VkFormat format, uint32_t resolution);

    struct Layer {
        API::ImageView attachment;
        API::Framebuffer framebuffer;
    };

    struct Frame {
        API::Image depth;
        API::ImageView sampledArray;
        std::vector<Layer> layers;
    };

    // Views reference their image and images reference the shared allocation.
    // Keep their addresses stable and release them in reverse dependency order.
    API::GraphicsPipeline _opaquePipeline;
    API::DeviceMemory _memory;
    std::vector<Frame> _frames;
    API::Sampler _raw;
    API::Sampler _hard;
    API::Sampler _pcf;
};

} // Render
} // Vulkan
} // Graphics
} // lug
