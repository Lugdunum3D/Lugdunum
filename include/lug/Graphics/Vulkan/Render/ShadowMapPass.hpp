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
struct DirectionalShadowCascades;
class RenderScene;
struct ShadowCascade;
struct ShadowMapStats;
} // Render

namespace Vulkan {

class Renderer;

namespace API {
class CommandBuffer;
} // API

namespace Render {

/// One view's shadow targets. Their extent is independent of the window and MSAA.
class ShadowMapPass final {
    friend struct ShadowFrameTest;

public:
    static bool supportsComparison(const Renderer& renderer);
    static std::unique_ptr<ShadowMapPass> create(const Renderer& renderer, uint32_t resolution,
                                                  std::size_t frameCount, uint32_t layerCount = 1);

    /// Requires an idle device and all lighting and inspector references retired.
    bool rebuildFrameResources(const Renderer& renderer, std::size_t frameCount);

    /// Record all layers before sampling. An empty map is a successful pass with zero draws.
    /// If supplied, accumulate per-layer statistics into the current frame.
    bool record(const API::CommandBuffer& commands, uint32_t frameIndex,
                const ::lug::Graphics::Render::RenderScene& scene,
                const ::lug::Graphics::Render::DirectionalShadowCascades& cascades, uint32_t& drawCalls,
                ::lug::Graphics::Render::ShadowMapStats* stats = nullptr) const;

    VkDescriptorImageInfo getRawDepth(uint32_t frameIndex) const;
    VkDescriptorImageInfo getLightingDepth(uint32_t frameIndex, bool pcf) const;

    ShadowMapPass(const ShadowMapPass&) = delete;
    ShadowMapPass& operator=(const ShadowMapPass&) = delete;

private:
    ShadowMapPass(VkFormat format, uint32_t resolution, uint32_t layerCount)
        : _format(format), _resolution(resolution), _layerCount(layerCount) {}

    bool initPipeline(const Renderer& renderer);
    bool initFrameResources(const Renderer& renderer, std::size_t frameCount);
    void destroyFrameResources();

    uint32_t recordLayer(const API::CommandBuffer& commands, const API::Framebuffer& framebuffer,
                         const ::lug::Graphics::Render::RenderScene& scene,
                         const ::lug::Graphics::Render::ShadowCascade& cascade) const;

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
    const VkFormat _format;
    const uint32_t _resolution;
    const uint32_t _layerCount;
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
