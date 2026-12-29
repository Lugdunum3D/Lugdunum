#pragma once

#include <memory>

#include <lug/Graphics/Export.hpp>
#include <lug/Graphics/Render/FrameScenes.hpp>
#include <lug/Graphics/Render/Window.hpp>
#include <lug/Graphics/Vulkan/API/CommandPool.hpp>
#include <lug/Graphics/Vulkan/API/DeviceMemory.hpp>
#include <lug/Graphics/Vulkan/API/Image.hpp>
#include <lug/Graphics/Vulkan/API/ImageView.hpp>
#include <lug/Graphics/Vulkan/API/Semaphore.hpp>
#include <lug/Graphics/Vulkan/API/Surface.hpp>
#include <lug/Graphics/Vulkan/API/Swapchain.hpp>
#include <lug/Graphics/Vulkan/Render/ForwardTargets.hpp>
#include <lug/Graphics/Vulkan/Render/SwapchainStatus.hpp>
#include <lug/Graphics/Vulkan/Vulkan.hpp>
#include <lug/Graphics/Vulkan/Gui.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {

namespace API {
class QueueFamily;
} // API

class Renderer;

namespace Render {

struct SwapchainChanges;
struct SwapchainConfig;

class LUG_GRAPHICS_API Window final : public ::lug::Graphics::Render::Window {
    friend struct SwapchainFrameTest;
    friend struct ShadowFrameTest;

private:
    struct AcquireImageData {
        API::Semaphore completeSemaphore;
        int imageIdx = -1;
    };


    struct FrameData {
        API::Semaphore allDrawsFinishedSemaphore{};
        API::Semaphore imageReadySemaphore{};
        VkSemaphore viewsFinished{VK_NULL_HANDLE};
        uint64_t lastFrameNumber{0};
        uint32_t lastViewCount{0};
        std::vector<API::CommandBuffer> cmdBuffers;
    };

public:
    Window() = delete;

    Window(lug::Graphics::Vulkan::Renderer& renderer);

    Window(const Window&) = delete;
    Window(Window&&) = delete;

    Window& operator=(const Window&) = delete;
    Window& operator=(Window&&) = delete;

    ~Window();

    bool pollEvent(lug::Window::Event&) override;
    bool isKeyboardCaptured() const override;
    bool isMouseCaptured() const override;

    FrameStatus beginFrame(const lug::System::Time& elapsedTime) override final;
    FrameStatus endFrame() override final;

    const API::Swapchain& getSwapchain() const;
    const ForwardTargets& getForwardTargets() const { return _forwardTargets; }
    // Valid between successful acquisition and presentation of this frame.
    const API::Image& getCurrentImage() const { return _swapchain.getImages()[_currentImageIndex]; }

    ::lug::Graphics::Render::View* createView(::lug::Graphics::Render::View::InitInfo& initInfo) override final;

    bool render() override final;

    uint16_t getWidth() const override final;
    uint16_t getHeight() const override final;

    static std::unique_ptr<Window> create(lug::Graphics::Vulkan::Renderer& renderer, Window::InitInfo& initInfo);

    bool initRender();
    void destroyRender();

    bool initGui();

    /// Only valid for ImGui commands in the current frame.
    uint64_t getShadowMapTextureId(const ::lug::Graphics::Render::View& view, const Gui::DepthDisplay& display = {});
    void publishShadowMap(const ::lug::Graphics::Render::View& view, VkDescriptorImageInfo image);
    bool waitForShadowMapReads();

private:
    bool init(Window::InitInfo& initInfo);
    bool initSurface();
    FrameStatus prepareSwapchain(SwapchainConfig& config);
    bool initPresentQueue();
    bool buildSwapchain(const SwapchainConfig& config, API::Swapchain& next);
    FrameStatus recreateSwapchain();
    bool rebuildSwapchainResources(const SwapchainChanges& changes);
    bool rebuildFrameResources(const SwapchainChanges& changes);
    bool initFramesData();
    bool resetFramesData();

    bool buildBeginCommandBuffer();
    bool buildEndCommandBuffer();
    bool buildCommandBuffers();

private:
    InitInfo _initInfo;

    lug::Graphics::Vulkan::Renderer& _renderer;
    API::Surface _surface{};
    API::Swapchain _swapchain{};
    ForwardTargets _forwardTargets{};
    SwapchainStatus _swapchainStatus{};

    const API::Queue* _presentQueue{nullptr};
    const API::QueueFamily* _presentQueueFamily{nullptr};
    uint32_t _currentImageIndex{0};

    ::lug::Graphics::Render::FrameScenes _frameScenes;
    std::vector<FrameData> _framesData;

    std::vector<AcquireImageData> _acquireImageDatas;

    API::CommandPool _commandPool{};

    lug::Graphics::Vulkan::Gui  _guiInstance;
    bool _isGuiInitialized;
};

#include <lug/Graphics/Vulkan/Render/Window.inl>

} // Render
} // Vulkan
} // Graphics
} // lug
