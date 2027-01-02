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

    struct FrameData {
        API::Semaphore glowCopyFinishedSemaphore{};
        API::Semaphore blurFinishedSemaphore{};
        API::Semaphore sampled{};

        std::vector<API::CommandBuffer> transferCmdBuffers;
        API::CommandBuffer graphicsCmdBuffer;

        std::vector<BlurPass> blurPasses;
        BlendPass blendPass;
        API::Fence fence;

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

    bool render(const std::vector<VkSemaphore>& waitSemaphores, uint32_t image);
    const API::ImageView& output(uint32_t i) const { return _framesData[i].blendPass.imageView; }
    const API::Semaphore& ready(uint32_t i) const { return _framesData[i].blurFinishedSemaphore; }
    const API::Semaphore& sampled(uint32_t i) const { return _framesData[i].sampled; }
    bool restore(const std::vector<VkSemaphore>& signalSemaphores, uint32_t image);

    // The new swapchain is already installed and the device is idle. Call these
    // on either side of the Forward attachment rebuild once bloom has been used.
    bool releaseSwapchainResources(bool rebuildOffscreen);
    bool onSwapchainRecreated(bool rebuildOffscreen);

private:
    bool initFrameData(size_t count);
    void releaseBindings(FrameData& frame);
    void destroyFrameData();
    bool initBlurPass();
    bool buildEndCommandBuffer();
    bool renderBlurPass(uint32_t currentImageIndex);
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

    API::CommandPool _graphicsCommandPool;
    API::CommandPool _transferQueueCommandPool;

    API::DeviceMemory _offscreenImagesMemory;

    API::GraphicsPipeline _horizontalPipeline;
    API::GraphicsPipeline _verticalPipeline;
    API::GraphicsPipeline _blendPipeline;

    std::unique_ptr<Render::DescriptorSetCache::BloomSampler> _texturesDescriptorSetCache;
};

} // Render
} // Vulkan
} // Graphics
} // lug
