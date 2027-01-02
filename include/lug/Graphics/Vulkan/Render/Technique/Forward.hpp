#pragma once

#include <memory>
#include <vector>

#include <lug/Graphics/Export.hpp>
#include <lug/Graphics/Vulkan/API/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/API/CommandPool.hpp>
#include <lug/Graphics/Vulkan/API/Fence.hpp>
#include <lug/Graphics/Vulkan/API/Framebuffer.hpp>
#include <lug/Graphics/Vulkan/API/Image.hpp>
#include <lug/Graphics/Vulkan/API/ImageView.hpp>
#include <lug/Graphics/Vulkan/API/Sampler.hpp>
#include <lug/Graphics/Vulkan/Render/BufferPool/Bloom.hpp>
#include <lug/Graphics/Vulkan/Render/BufferPool/Camera.hpp>
#include <lug/Graphics/Vulkan/Render/BufferPool/Light.hpp>
#include <lug/Graphics/Vulkan/Render/BufferPool/Material.hpp>
#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/Camera.hpp>
#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/Light.hpp>
#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/Material.hpp>
#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/MaterialTextures.hpp>
#include <lug/Graphics/Vulkan/Render/DescriptorSetCache/SkyBox.hpp>
#include <lug/Graphics/Vulkan/Render/GpuProfiler.hpp>
#include <lug/Graphics/Vulkan/Render/LightGrid.hpp>
#include <lug/Graphics/Vulkan/Render/RenderResolution.hpp>
#include <lug/Graphics/Vulkan/Render/TemporalJitter.hpp>
#include <lug/Graphics/Vulkan/Render/Technique/MotionHistory.hpp>
#include <lug/Graphics/Vulkan/Render/Technique/Technique.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {

namespace API {
class Queue;
} // API

namespace Render {

class BloomPass;
class HdrPass;
class TemporalUpscaler;
class ShadowMapPass;
struct ForwardFrameTest;
struct MotionProbe;
struct BloomFrameTest;
struct ShadowFrameTest;

namespace Technique {

// Views render sequentially and share one set of pools per Vulkan renderer.
struct ForwardPools {
    explicit ForwardPools(Renderer& renderer);

    BufferPool::Camera cameraBuffers;
    BufferPool::Bloom bloomBuffers;
    BufferPool::Shadow shadowBuffers;
    BufferPool::Material materialBuffers;

    // Destroy the descriptor sets before the buffers they reference.
    DescriptorSetCache::Camera cameraSets;
    DescriptorSetCache::Light lightSets;
    DescriptorSetCache::Material materialSets;
    DescriptorSetCache::MaterialTextures materialTextureSets;
    DescriptorSetCache::SkyBox skyBoxSets;
};

class LUG_GRAPHICS_API Forward final : public Technique {
    friend struct Render::ForwardFrameTest;
    friend struct Render::MotionProbe;
    friend struct Render::BloomFrameTest;
    friend struct Render::ShadowFrameTest;

private:
    struct ImageSet {
        API::Image image;
        API::ImageView imageView;
    };

    struct FrameData {
        struct {
            // Used to check the validity of the data
            Renderer::Antialiasing antialiasing{Renderer::Antialiasing::NoAA};

            // Memory containing the image and the depth buffer
            API::DeviceMemory memory;

            const API::ImageView* swapchainImageView{nullptr};

            ImageSet sampledSkyboxImage;
            ImageSet sampledSceneImage;
            ImageSet sampledGlowImage;

            ImageSet skyboxImage;
            ImageSet sceneImage;
            ImageSet glowImage;
            ImageSet depthBuffer;

            API::Framebuffer framebuffer;
        } framebuffer;

        API::Fence renderFence;
        API::CommandBuffer renderCmdBuffer;

        API::Fence transferFence;
        API::CommandBuffer transferCmdBuffer;
        API::Semaphore transferSemaphore;
        API::Semaphore drawPassCompleteSemaphore;

        const BufferPool::SubBuffer* cameraBuffer{nullptr};
        const BufferPool::SubBuffer* bloomBuffer{nullptr};
        std::unique_ptr<BufferPool::LightBuffer> lights;
        const BufferPool::SubBuffer* shadowBuffer{nullptr};
        std::vector<const BufferPool::SubBuffer*> materialBuffers;

        const DescriptorSetCache::DescriptorSet* cameraDescriptorSet{nullptr};
        const DescriptorSetCache::DescriptorSet* skyBoxDescriptorSet{nullptr};
        const DescriptorSetCache::DescriptorSet* lightDescriptorSet{nullptr};
        std::vector<const DescriptorSetCache::DescriptorSet*> materialDescriptorSets;
        std::vector<const DescriptorSetCache::DescriptorSet*> materialTexturesDescriptorSets;
    };

public:
    Forward(Renderer& renderer, View& renderView);

    Forward(const Forward&) = delete;
    Forward(Forward&&) = delete;

    Forward& operator=(const Forward&) = delete;
    Forward& operator=(Forward&&) = delete;

    ~Forward();

    bool render(
        const ::lug::Graphics::Render::RenderScene& scene,
        const Render::Queue& renderQueue,
        const API::Semaphore& imageReadySemaphore,
        const API::Semaphore& drawCompleteSemaphore,
        uint32_t currentImageIndex
    ) override final;

    bool init(const std::vector<API::ImageView>& imageViews) override final;
    void destroy() override final;

    bool onSwapchainRecreated(const std::vector<API::ImageView>& imageViews) override final;

    ToneMappingCapture* getToneMappingCapture() override;
    VkRect2D getDisplayArea() const { return _resolution.displayArea; }
    VkRect2D getDisplayScissor() const;
    const API::Image& getBackgroundImage(uint32_t currentImageIndex) const;
    const API::Image& getGlowOffscreenImage(uint32_t currentImageIndex) const;
    const API::ImageView& getGlowOffscreenImageView(uint32_t currentImageIndex) const;
    const API::Image& getSceneOffscreenImage(uint32_t currentImageIndex) const;
    const API::ImageView& getSceneOffscreenImageView(uint32_t currentImageIndex) const;

private:
    struct ShadowMapConfig {
        uint32_t resolution{0};
        uint32_t layerCount{0};
    };

    bool updateShadowMap(ShadowMapConfig requested);
    bool initShadowFallback(const API::CommandBuffer& commands);
    bool initFrameData(size_t count);
    void destroyFrameData();
    bool releasePostProcess(bool rebuildOffscreen);
    bool rebuildPostProcess(bool rebuildOffscreen);
    bool configureResolution(const std::vector<API::ImageView>& imageViews, double scale);
    bool usesSwapchainBackground(const FrameData& frame) const;
    const API::ImageView* backgroundView(const FrameData& frame) const;
    bool rebuildFrameResources(const std::vector<API::ImageView>& imageViews, bool rebuildOffscreen);
    bool initAttachments(FrameData& frameData);
    bool buildFramebuffer(FrameData& frameData);

private:
    RenderResolution _resolution;
    LightGrid _lightGrid;
    std::vector<FrameData> _framesData;

    const API::Queue* _graphicsQueue{nullptr};
    API::CommandPool _graphicsCommandPool;

    const API::Queue* _transferQueue{nullptr};
    API::CommandPool _transferCommandPool;

    MotionHistory _motion;
    TemporalJitter _jitter;
    GpuProfiler _gpuProfiler;
    ForwardPools& _pools;
    std::unique_ptr<BloomPass> _bloomPass;
    std::unique_ptr<TemporalUpscaler> _upscaler;
    std::unique_ptr<HdrPass> _hdrPass;
    std::unique_ptr<ShadowMapPass> _shadowMapPass;
    ShadowMapConfig _requestedShadowMap;

    API::DeviceMemory _fallbackMemory;
    ImageSet _shadowFallback;
    API::Sampler _fallbackSampler;
};

} // Technique
} // Render
} // Vulkan
} // Graphics
} // lug
