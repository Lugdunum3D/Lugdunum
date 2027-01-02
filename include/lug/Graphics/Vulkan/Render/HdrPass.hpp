#pragma once

#include <memory>
#include <vector>

#include <lug/Graphics/Export.hpp>
#include <lug/Graphics/Vulkan/API/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/API/CommandPool.hpp>
#include <lug/Graphics/Vulkan/API/Fence.hpp>
#include <lug/Graphics/Vulkan/API/Framebuffer.hpp>
#include <lug/Graphics/Vulkan/API/GraphicsPipeline.hpp>
#include <lug/Graphics/Vulkan/API/Image.hpp>
#include <lug/Graphics/Vulkan/API/ImageView.hpp>
#include <lug/Graphics/Vulkan/API/Sampler.hpp>
#include <lug/Graphics/Vulkan/Render/Technique/Forward.hpp>
#include <lug/Graphics/Vulkan/Render/ToneMappingCapture.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {

class Renderer;

namespace Render {

namespace DescriptorSetCache {
    class BloomSampler;
    class DescriptorSet;
};

class Window;

// Presentation and readback outlive any optional upstream effect.
class LUG_GRAPHICS_API HdrPass {
    friend struct BloomFrameTest;
public:
    enum class Input { Scene, Bloom, Upscaled };

    HdrPass(Renderer& renderer, Window& window, Technique::Forward& forward, GpuProfiler& profiler);
    ~HdrPass();
    HdrPass(const HdrPass&) = delete;
    HdrPass& operator=(const HdrPass&) = delete;

    bool init();
    bool releaseSwapchainResources(bool rebuildOffscreen);
    bool onSwapchainRecreated(API::CommandPool& pool);
    bool waitForOutput(uint32_t image) const;
    ToneMappingCapture& getToneMappingCapture() { return _capture; }

    bool render(const API::ImageView& imageView, Input input,
                const std::vector<VkSemaphore>& signalSemaphores,
                const std::vector<VkSemaphore>& waitSemaphores, uint32_t currentImageIndex);

private:
    struct FrameData {
        API::CommandBuffer commands;
        API::Framebuffer framebuffer;
        API::Fence fence;
        const DescriptorSetCache::DescriptorSet* binding{nullptr};
    };

    bool initPipeline();
    void releaseBinding(FrameData& frame);

    Renderer& _renderer;
    Window& _window;
    Technique::Forward& _forward;
    GpuProfiler& _profiler;
    const API::Queue* _graphicsQueue{nullptr};
    API::GraphicsPipeline _pipeline;
    API::Sampler _sampler;
    std::unique_ptr<DescriptorSetCache::BloomSampler> _texturesDescriptorSetCache;
    std::vector<FrameData> _framesData;
    ToneMappingCapture _capture;
};

} // Render
} // Vulkan
} // Graphics
} // lug
