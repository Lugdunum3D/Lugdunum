#pragma once

#include <array>
#include <memory>
#include <vector>

#include <lug/Graphics/Export.hpp>
#include <lug/Graphics/Vulkan/API/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/API/CommandPool.hpp>
#include <lug/Graphics/Vulkan/API/DeviceMemory.hpp>
#include <lug/Graphics/Vulkan/API/Fence.hpp>
#include <lug/Graphics/Vulkan/API/Framebuffer.hpp>
#include <lug/Graphics/Vulkan/API/GraphicsPipeline.hpp>
#include <lug/Graphics/Vulkan/API/Image.hpp>
#include <lug/Graphics/Vulkan/API/ImageView.hpp>
#include <lug/Graphics/Vulkan/API/Sampler.hpp>
#include <lug/Graphics/Vulkan/API/Semaphore.hpp>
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

class LUG_GRAPHICS_API BloomPass {
    friend struct BloomFrameTest;

private:
    struct BlurPass {
        // We need 2 passes to blur : one vertical blur, one horizontal blur
        // Each pass has different color attachment
        std::array<API::Image, 2> images;
        std::array<API::ImageView, 2> imagesViews;
        std::array<API::Sampler, 2> samplers;
        std::array<API::Framebuffer, 2> framebuffers;
    };

    struct BlendPass {
        API::Image image;
        API::ImageView imageView;
        API::Sampler sampler;
        API::Framebuffer framebuffer;
    };

    struct HdrPass {
        API::Semaphore hdrFinishedSemaphore;
        std::vector<const Render::DescriptorSetCache::DescriptorSet*> texturesDescriptorSets;
        API::Fence fence;
    };

    struct FrameData {
        API::Semaphore glowCopyFinishedSemaphore{};
        API::Semaphore blurFinishedSemaphore{};
        API::Semaphore bloomFinishedSemaphores{};

        std::vector<API::CommandBuffer> transferCmdBuffers;
        API::CommandBuffer graphicsCmdBuffer;
        API::CommandBuffer hdrCmdBuffer;

        std::vector<BlurPass> blurPasses;
        BlendPass blendPass;
        HdrPass hdrPass;
        API::Fence fence;

        API::Framebuffer hdrFramebuffer;

        std::vector<const Render::DescriptorSetCache::DescriptorSet*> texturesDescriptorSets;
    };

public:
    BloomPass(lug::Graphics::Vulkan::Renderer& renderer, lug::Graphics::Vulkan::Render::Window& window, lug::Graphics::Vulkan::Render::Technique::Forward& forward,
              GpuProfiler& profiler);

    BloomPass(const BloomPass&) = delete;
    BloomPass(BloomPass&&) = delete;

    BloomPass& operator=(const BloomPass&) = delete;
    BloomPass& operator=(BloomPass&&) = delete;

    ~BloomPass();

    bool init();

    void destroy();

    // Covers all graphics timestamps for the previous use of this image.
    bool waitForOutput(uint32_t image) const;
    bool endFrame(const std::vector<VkSemaphore>& signalSemaphores, const std::vector<VkSemaphore>& waitSemaphores, uint32_t currentImageIndex);
    bool renderHdr(
        const API::Image& image,
        const API::ImageView& imageView,
        const std::vector<VkSemaphore>& signalSemaphores,
        const std::vector<VkSemaphore>& waitSemaphores,
        uint32_t currentImageIndex
    );

    const Vulkan::API::Semaphore& getBloomSemaphore(uint32_t currentImageIndex) const;
    const Vulkan::API::Semaphore& getHdrSemaphore(uint32_t currentImageIndex) const;

    ToneMappingCapture& getToneMappingCapture() { return _capture; }
    // The new swapchain is already installed and the device is idle. Call these
    // on either side of the Forward attachment rebuild, even with bloom disabled.
    bool releaseSwapchainResources(bool rebuildOffscreen);
    bool onSwapchainRecreated(bool rebuildOffscreen);

private:
    bool initFrameData(size_t count);
    void releaseBindings(FrameData& frame);
    void destroyFrameData();
    bool initBlurPass();
    bool buildEndCommandBuffer();
    bool renderBlurPass(uint32_t currentImageIndex);
    bool initHdrPipeline();
    bool initBlendPipeline();
    bool initBlurPipeline(API::GraphicsPipeline& pipeline, int blurDirection);
    bool initPipelines();

private:
    lug::Graphics::Vulkan::Renderer& _renderer;
    lug::Graphics::Vulkan::Render::Window& _window;
    lug::Graphics::Vulkan::Render::Technique::Forward& _forward;

    GpuProfiler& _profiler;

    const API::Queue* _transferQueue{nullptr};
    const API::Queue* _graphicsQueue{nullptr};

    std::vector<FrameData> _framesData;
    ToneMappingCapture _capture;

    API::CommandPool _graphicsCommandPool;
    API::CommandPool _transferQueueCommandPool;

    API::DeviceMemory _offscreenImagesMemory;

    API::GraphicsPipeline _horizontalPipeline;
    API::GraphicsPipeline _verticalPipeline;
    API::GraphicsPipeline _blendPipeline;
    API::GraphicsPipeline _hdrPipeline;

    std::unique_ptr<Render::DescriptorSetCache::BloomSampler> _texturesDescriptorSetCache;
};

} // Render
} // Vulkan
} // Graphics
} // lug
