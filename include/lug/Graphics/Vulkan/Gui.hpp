#pragma once

#include <memory>
#include <unordered_map>
#include <lug/Graphics/Export.hpp>
#include <lug/Graphics/Vulkan/API/Builder/GraphicsPipeline.hpp>
#include <lug/Graphics/Vulkan/API/Builder/DescriptorPool.hpp>
#include <lug/Graphics/Vulkan/API/Builder/DeviceMemory.hpp>
#include <lug/Graphics/Vulkan/API/Builder/CommandPool.hpp>
#include <lug/Graphics/Vulkan/API/Builder/ImageView.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Semaphore.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Buffer.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Image.hpp>
#include <lug/Graphics/Vulkan/API/GraphicsPipeline.hpp>
#include <lug/Graphics/Vulkan/API/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/API/DescriptorSet.hpp>
#include <lug/Graphics/Vulkan/API/QueueFamily.hpp>
#include <lug/Graphics/Vulkan/API/Framebuffer.hpp>
#include <lug/Graphics/Vulkan/API/Sampler.hpp>
#include <lug/Graphics/Render/Texture.hpp>
#include <lug/Graphics/Vulkan/API/Fence.hpp>
#include <lug/Graphics/Vulkan/API/Queue.hpp>
#include <lug/Graphics/Render/Window.hpp>
#include <lug/System/Time.hpp>
#include <lug/Math/Vector.hpp>

struct ImGuiContext;

namespace lug {
namespace Graphics {
namespace Vulkan {

namespace Render {
    namespace DescriptorSetCache {
        class GuiTexture;
        class DescriptorSet;
    };
    class Window;
    struct SwapchainFrameTest;
    struct ShadowFrameTest;
} // Render

class Renderer;

class LUG_GRAPHICS_API Gui {
    friend struct Render::SwapchainFrameTest;
    friend struct Render::ShadowFrameTest;

private:
    // UI params are set via push constants
    struct PushConstBlock {
        lug::Math::Vec2f scale;
        lug::Math::Vec2f translate;
    };

    struct HostBuffer {
        API::DeviceMemory memory;
        API::Buffer buffer;
        VkDeviceSize capacity{0};
        void* data{nullptr};

        void unmap();
    };

    struct AtlasTexture {
        API::DeviceMemory memory;
        API::Image image;
        API::ImageView view;
    };

    struct FrameData {
        API::Framebuffer framebuffer;
        Vulkan::API::Semaphore semaphore;
        Vulkan::API::Fence fence;
        Vulkan::API::CommandBuffer commandBuffer;

        std::vector<const Render::DescriptorSetCache::DescriptorSet*> texturesDescriptorSets;

        bool sampledDepth{false};

        HostBuffer vertices;
        HostBuffer indices;
        HostBuffer uploads;
        // Hold references until the fence for this frame signals.
        std::vector<std::shared_ptr<AtlasTexture>> textures;
    };

public:
    Gui(lug::Graphics::Vulkan::Renderer& renderer, lug::Graphics::Vulkan::Render::Window &window);

    Gui(const Gui&) = delete;
    Gui(Gui&& gui) = delete;

    Gui& operator=(const Gui&) = delete;
    Gui& operator=(Gui&& fence) = delete;

    ~Gui();

    void destroy();

    bool init(const std::vector<API::ImageView>& imageViews);
    bool initFramebuffers(const std::vector<API::ImageView>&);

    bool beginFrame(const lug::System::Time& elapsedTime, uint32_t currentImageIndex);

    // Widgets are built before render targets are recorded. Resolve requested images
    // during rendering, without exposing Vulkan handles to ImGui.
    struct DepthDisplay {
        enum class Mode : uint32_t { Raw, Inverted, Contrast, FalseColor };
        Mode mode{Mode::Inverted};
        float contrast{2.0f};
        float brightness{0.1f};
        uint32_t layer{0};
    };

    uint64_t requestDepthImage(const void* source, const DepthDisplay& display);
    void publishDepthImage(const void* source, VkDescriptorImageInfo image);
    bool waitForDepthReads();

    bool endFrame(const std::vector<VkSemaphore>& waitSemaphores, uint32_t currentImageIndex);

    void processEvent(const lug::Window::Event& event);

    const Vulkan::API::Semaphore& getSemaphore(uint32_t currentImageIndex) const;

private:
    bool ensureBuffer(HostBuffer& buffer, VkDeviceSize size, VkBufferUsageFlags usage);
    bool updateBuffers(FrameData& frame);
    bool updateTextures(FrameData& frame);
    bool createTexture(AtlasTexture& texture, uint32_t width, uint32_t height);
    bool initFrameData(size_t count);
    void destroyFrameData();
    bool initPipeline(API::GraphicsPipeline& pipeline, const char* fragmentShader);
    bool releaseFrame(FrameData& frame);

private:
    lug::Graphics::Vulkan::Renderer& _renderer;
    lug::Graphics::Vulkan::Render::Window& _window;

    const API::Queue* _graphicQueue{nullptr};
    ImGuiContext* _context{nullptr};

    std::unique_ptr<Render::DescriptorSetCache::GuiTexture> _texturesDescriptorSetCache;

    API::CommandPool _graphicQueueCommandPool{};
    API::Sampler _atlasSampler;
    std::unordered_map<uint64_t, std::shared_ptr<AtlasTexture>> _textures;

    API::GraphicsPipeline _pipeline;
    API::GraphicsPipeline _depthPipeline;

    struct DepthRequest {
        const void* source;
        uint64_t id;
        DepthDisplay display;
        VkDescriptorImageInfo image;
    };
    std::vector<DepthRequest> _depthRequests;
    uint64_t _nextDepthId{1};

    std::vector<FrameData> _framesData;
};

} // Vulkan
} // Graphics
} // lug
