#include <cstring>
#include <utility>
#include <imgui.h>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/Graphics/Vulkan/Render/SkyBox.hpp>
#include <lug/Graphics/Vulkan/Render/SwapchainChanges.hpp>
#include <lug/Graphics/Vulkan/Render/SwapchainConfig.hpp>
#include <lug/Graphics/Vulkan/Render/View.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/Graphics/Vulkan/API/Builder/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/API/Builder/CommandPool.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Fence.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Image.hpp>
#include <lug/Graphics/Vulkan/API/Builder/ImageView.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Semaphore.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Surface.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Swapchain.hpp>
#include <lug/Graphics/Vulkan/API/Instance.hpp>
#include <lug/System/Logger/Logger.hpp>

#if defined(LUG_SYSTEM_WINDOWS)
    #include <lug/Window/Win32/WindowImplWin32.hpp>
#elif defined(LUG_SYSTEM_LINUX)
    #include <lug/Window/Unix/WindowImplX11.hpp>
#elif defined(LUG_SYSTEM_ANDROID)
    #include <lug/Window/Android/WindowImplAndroid.hpp>
#endif

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

Window::Window(lug::Graphics::Vulkan::Renderer& renderer) : _renderer(renderer), _guiInstance(_renderer, *this), _isGuiInitialized(false) {}

Window::~Window() {
    destroyRender();
}

bool Window::isKeyboardCaptured() const {
    return _isGuiInitialized && ImGui::GetIO().WantCaptureKeyboard;
}

bool Window::isMouseCaptured() const {
    return _isGuiInitialized && ImGui::GetIO().WantCaptureMouse;
}

bool Window::pollEvent(lug::Window::Event& event) {
    if (lug::Window::Window::pollEvent(event)) {
        if (event.type == lug::Window::Event::Type::Resize) {
            _swapchainStatus.requestRecreation();
        }

        if (_isGuiInitialized) {
            _guiInstance.processEvent(event);
        }

        return true;
    }

    return false;
}

FrameStatus Window::beginFrame(const lug::System::Time& elapsedTime) {
    if (isMinimized() || !getWidth() || !getHeight()) {
        return FrameStatus::Deferred;
    }
    if (_swapchainStatus.needsRecreation()) {
        const auto status = recreateSwapchain();
        if (status != FrameStatus::Ready) {
            return status;
        }
        _swapchainStatus.recreated();
    }

    AcquireImageData* acquireImageData = nullptr;
    for (auto& data : _acquireImageDatas) {
        if (data.imageIdx == -1) {
            acquireImageData = &data;
            break;
        }
    }
    if (!acquireImageData) {
        LUG_LOG.error("Window::beginFrame: No free acquire semaphore");
        return FrameStatus::Error;
    }

    // One bounded attempt per event pump. No image or semaphore is consumed on deferral.
    constexpr uint64_t timeoutNs = 100'000'000; // 100 ms
    uint32_t imageIndex{};
    const auto result = _swapchain.getNextImage(&imageIndex, static_cast<VkSemaphore>(acquireImageData->completeSemaphore), timeoutNs);
    const auto status = _swapchainStatus.onAcquire(result);
    if (status == FrameStatus::Error) {
        LUG_LOG.error("Window::beginFrame: vkAcquireNextImageKHR failed: {}", result);
    }
    if (status != FrameStatus::Ready) {
        return status;
    }

    _currentImageIndex = imageIndex;
    if (_isGuiInitialized && !_guiInstance.beginFrame(elapsedTime, _currentImageIndex)) {
        return FrameStatus::Error;
    }

    // Reacquiring this image retires the previous wait on its acquire semaphore.
    for (auto& data : _acquireImageDatas) {
        if (data.imageIdx == static_cast<int>(imageIndex)) {
            data.imageIdx = -1;
        }
    }
    acquireImageData->imageIdx = static_cast<int>(imageIndex);

    FrameData& frameData = _framesData[_currentImageIndex];
    API::CommandBuffer& cmdBuffer = frameData.cmdBuffers[0];

    const bool submitted = _presentQueue->submit(
        cmdBuffer,
        {static_cast<VkSemaphore>(frameData.imageReadySemaphore)},
        {static_cast<VkSemaphore>(acquireImageData->completeSemaphore)},
        {VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT}
    );
    return submitted ? FrameStatus::Ready : FrameStatus::Error;
}

FrameStatus Window::endFrame() {
    FrameData& frameData = _framesData[_currentImageIndex];
    VkSemaphore waitSemaphore = frameData.viewsFinished;

    if (_isGuiInitialized) {
        if (!_guiInstance.endFrame({waitSemaphore}, _currentImageIndex)) {
            return FrameStatus::Error;
        }
        waitSemaphore = static_cast<VkSemaphore>(_guiInstance.getSemaphore(_currentImageIndex));
    }

    if (!_presentQueue->submit(
        frameData.cmdBuffers[1],
        {static_cast<VkSemaphore>(frameData.allDrawsFinishedSemaphore)},
        {waitSemaphore},
        {VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT}
    )) {
        return FrameStatus::Error;
    }

    const auto result = _swapchain.present(_presentQueue, _currentImageIndex, static_cast<VkSemaphore>(frameData.allDrawsFinishedSemaphore));
    const auto status = _swapchainStatus.onPresent(result);
    if (status == FrameStatus::Error) {
        LUG_LOG.error("Window::endFrame: vkQueuePresentKHR failed: {}", result);
    }
    return status;
}

lug::Graphics::Render::View* Window::createView(lug::Graphics::Render::View::InitInfo& initInfo) {
    std::unique_ptr<View> renderView = std::make_unique<View>(_renderer, this);

    if (!renderView->init(initInfo, _presentQueue, _swapchain.getImagesViews())) {
        return nullptr;
    }

    _renderViews.push_back(std::move(renderView));

    return _renderViews.back().get();
}

bool Window::render() {
    FrameData& frameData = _framesData[_currentImageIndex];
    const API::Semaphore* ready = &frameData.imageReadySemaphore;

    auto& stats = _renderer.getCurrentFrameStats();
    stats.gpu.frameNumber = frameData.lastFrameNumber;
    uint32_t renderedViews = 0;
    _frameScenes.beginFrame();
    // Each active view consumes the previous signal and passes its own to the next view.
    for (const auto& renderView : _renderViews) {
        auto& view = static_cast<View&>(*renderView);
        const auto camera = view.getCamera();
        if (!camera || !camera->getParent()) {
            continue;
        }
        if (!view.render(_frameScenes, *ready, _currentImageIndex)) {
            return false;
        }
        ++renderedViews;
        ready = &view.getDrawCompleteSemaphore(_currentImageIndex);
    }

    // Never combine partial results when a view is skipped, resized or unable to provide timings.
    if (!stats.gpu.viewCount || stats.gpu.viewCount != frameData.lastViewCount || renderedViews != frameData.lastViewCount) {
        stats.gpu = {};
    }
    frameData.lastFrameNumber = stats.frameNumber;
    frameData.lastViewCount = renderedViews;
    frameData.viewsFinished = static_cast<VkSemaphore>(*ready);
    return true;
}

std::unique_ptr<Window>

Window::create(lug::Graphics::Vulkan::Renderer& renderer, Window::InitInfo& initInfo) {
    std::unique_ptr<Window> window(new Window(renderer));

    if (!window->init(initInfo)) {
        return nullptr;
    }

    return window;
}

/**
 * Init surface
 * @return Success
 */
bool Window::initSurface() {
    VkResult result{VK_SUCCESS};
    API::Builder::Surface surfaceBuilder(_renderer.getInstance());

#if defined(LUG_SYSTEM_WINDOWS) // Win32 surface
    surfaceBuilder.setWindowInformations(_impl->getHinstance(), _impl->getHandle());
#elif defined(LUG_SYSTEM_LINUX) // Linux surface
    surfaceBuilder.setWindowInformations(_impl->getDisplay(), _impl->getWindow());
#elif defined(LUG_SYSTEM_ANDROID) // Android Surface
    surfaceBuilder.setWindowInformations(_impl->getWindow());
#endif

    if (!surfaceBuilder.build(_surface, &result)) {
        LUG_LOG.error("RendererWindow: Can't initialize surface: {}", result);
        return false;
    }

    return true;
}

FrameStatus Window::prepareSwapchain(SwapchainConfig& config) {
    auto* info = _renderer.getPhysicalDeviceInfo();
    const auto surface = static_cast<VkSurfaceKHR>(_surface);
    PhysicalDeviceInfo::Swapchain support{};
    auto result = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(info->handle, surface, &support.capabilities);
    if (result != VK_SUCCESS) {
        LUG_LOG.error("Window::prepareSwapchain: Can't get surface capabilities: {}", result);
        return FrameStatus::Error;
    }

    const auto status = config.select(support.capabilities, {_mode.width, _mode.height}, _initInfo.allowReadback);
    if (status == FrameStatus::Error) {
        LUG_LOG.error("Window::prepareSwapchain: Unsupported surface extent, image count or usage (flags {})",
                      support.capabilities.supportedUsageFlags);
    }
    if (status != FrameStatus::Ready) {
        return status;
    }

    // Surface support can change between the count and data queries during a resize.
    const auto enumerate = [&](auto query, auto& values) {
        uint32_t count = 0;
        auto code = query(info->handle, surface, &count, nullptr);
        if (code == VK_SUCCESS && count) {
            values.resize(count);
            code = query(info->handle, surface, &count, values.data());
            if (code == VK_SUCCESS) {
                values.resize(count);
            }
        }
        return code;
    };
    result = enumerate(vkGetPhysicalDeviceSurfaceFormatsKHR, support.formats);
    if (result == VK_SUCCESS) {
        result = enumerate(vkGetPhysicalDeviceSurfacePresentModesKHR, support.presentModes);
    }
    if (result == VK_INCOMPLETE) {
        return FrameStatus::Deferred;
    }
    if (result != VK_SUCCESS || support.formats.empty() || support.presentModes.empty()) {
        LUG_LOG.error("Window::prepareSwapchain: No usable surface formats or present modes: {}", result);
        return FrameStatus::Error;
    }

    info->swapchain = std::move(support);
    return FrameStatus::Ready;
}

uint64_t Window::getShadowMapTextureId(const ::lug::Graphics::Render::View& view, const Gui::DepthDisplay& display) {
    return _guiInstance.requestDepthImage(&view, display);
}

void Window::publishShadowMap(const ::lug::Graphics::Render::View& view, VkDescriptorImageInfo image) {
    if (_isGuiInitialized) {
        _guiInstance.publishDepthImage(&view, image);
    }
}

bool Window::waitForShadowMapReads() {
    return !_isGuiInitialized || _guiInstance.waitForDepthReads();
}

bool Window::initGui() {
    if (!_guiInstance.init(_swapchain.getImagesViews())) {
        LUG_LOG.error("RendererWindow: Failed to initialise Gui");
        return false;
    }

    _isGuiInitialized = true;
    return _isGuiInitialized;
}

bool Window::initPresentQueue() {
    PhysicalDeviceInfo* info = _renderer.getPhysicalDeviceInfo();

    LUG_ASSERT(info != nullptr, "PhysicalDeviceInfo cannot be null");

    // Get present queue families
    {
        VkResult result{VK_SUCCESS};
        for (auto& queueFamily : _renderer.getDevice().getQueueFamilies()) {
            VkBool32 supported = 0;
            result = vkGetPhysicalDeviceSurfaceSupportKHR(info->handle, queueFamily.getIdx(), static_cast<VkSurfaceKHR>(_surface), &supported);

            if (result != VK_SUCCESS) {
                LUG_LOG.error("RendererWindow: Can't check if queue supports presentation: {}", result);
                return false;
            }

            queueFamily.supportsPresentation(!!supported);
        }
    }

    // Get present queue family and retrieve the first queue
    {
        _presentQueueFamily = _renderer.getDevice().getQueueFamily(0, true);
        if (!_presentQueueFamily) {
            LUG_LOG.error("Window::initPresentQueue: Can't find presentation queue family");
            return false;
        }
        _presentQueue = &_presentQueueFamily->getQueues().front();
        if (!_presentQueue) {
            LUG_LOG.error("Window::initPresentQueue: Can't find presentation queue");
            return false;
        }
    }

    // Create command pool of present queue
    {
        VkResult result{VK_SUCCESS};
        API::Builder::CommandPool commandPoolBuilder(_renderer.getDevice(), *_presentQueueFamily);
        if (!commandPoolBuilder.build(_commandPool, &result)) {
            LUG_LOG.error("Window::initPresentQueue: Can't create a command pool: {}", result);
            return false;
        }
    }

    return true;
}

FrameStatus Window::recreateSwapchain() {
    SwapchainConfig config;
    const auto status = prepareSwapchain(config);
    if (status != FrameStatus::Ready) {
        return status;
    }

    // A deferred configuration must leave the current generation completely untouched.
    if (!_renderer.getDevice().waitIdle()) {
        return FrameStatus::Error;
    }
    API::Swapchain next;
    if (!buildSwapchain(config, next)) {
        // vkCreateSwapchainKHR retires oldSwapchain even on failure. Never acquire from it again.
        return FrameStatus::Error;
    }
    const auto changes = SwapchainChanges::between(_swapchain, next);
    if (changes.requiresRendererReinitialization()) {
        LUG_LOG.error("Window::recreateSwapchain: changing format or color space requires renderer reinitialization");
        return FrameStatus::Error;
    }

    // Keep the old image views alive through the last Forward rebuild. No image
    // may be acquired until all views, including inactive ones, are ready.
    API::Swapchain previous = std::move(_swapchain);
    _swapchain = std::move(next);
    return rebuildSwapchainResources(changes) ? FrameStatus::Ready : FrameStatus::Error;
}

bool Window::resetFramesData() {
    // Image indices belong to one swapchain only, including same-size replacements.
    _currentImageIndex = 0;
    for (auto& data : _acquireImageDatas) {
        data.imageIdx = -1;
    }
    for (auto& frame : _framesData) {
        frame.viewsFinished = VK_NULL_HANDLE;
        frame.lastFrameNumber = 0;
        frame.lastViewCount = 0;
        for (auto& commandBuffer : frame.cmdBuffers) {
            if (!commandBuffer.reset()) {
                return false;
            }
        }
    }

    return buildCommandBuffers();
}

// Called with the device idle. Even an identical configuration has new image handles.
bool Window::rebuildFrameResources(const SwapchainChanges& changes) {
    const auto& imageViews = _swapchain.getImagesViews();
    if (changes.imageCountChanged) {
        if (!initFramesData()) {
            return false;
        }
        for (auto& renderView : _renderViews) {
            if (!static_cast<View&>(*renderView).initFrameData(imageViews.size())) {
                return false;
            }
        }
    } else if (!resetFramesData()) {
        return false;
    }
    return !_isGuiInitialized || _guiInstance.initFramebuffers(imageViews);
}

bool Window::rebuildSwapchainResources(const SwapchainChanges& changes) {
    if (!rebuildFrameResources(changes)) {
        return false;
    }
    const auto& imageViews = _swapchain.getImagesViews();
    for (auto& renderView : _renderViews) {
        auto& view = static_cast<View&>(*renderView);
        view.update();
        if (!view.getRenderTechnique()->onSwapchainRecreated(imageViews)) {
            return false;
        }
    }
    return true;
}

bool Window::buildSwapchain(const SwapchainConfig& config, API::Swapchain& next) {
    const auto* graphicsFamily = _renderer.getDevice().getQueueFamily(VK_QUEUE_GRAPHICS_BIT);
    if (!graphicsFamily) {
        return false;
    }

    API::Builder::Swapchain builder(_renderer.getDevice());
    builder.setPreferences(_renderer.getPreferences().swapchain);
    builder.setImageUsage(config.usage);
    builder.setImageColorSpace(VK_COLOR_SPACE_SRGB_NONLINEAR_KHR);
    builder.setMinImageCount(config.minImageCount);
    builder.setImageExtent(config.extent);
    builder.setPreTransform(config.transform);
    builder.setSurface(static_cast<VkSurfaceKHR>(_surface));
    builder.setOldSwapchain(static_cast<VkSwapchainKHR>(_swapchain));
    builder.setQueueFamilyIndices({_presentQueueFamily->getIdx(), graphicsFamily->getIdx()});

    VkResult result{VK_SUCCESS};
    if (!builder.build(next, &result)) {
        if (result != VK_SUCCESS) {
            LUG_LOG.error("Window::buildSwapchain: vkCreateSwapchainKHR failed: {}", result);
        }
        return false;
    }
    return true;
}

bool Window::initFramesData() {
    const auto count = _swapchain.getImages().size();
    if (!count) {
        return false;
    }

    std::vector<FrameData> frames(count);
    // Acquire needs one free semaphore before we know which image is recycled.
    std::vector<AcquireImageData> acquisitions(count + 1);
    API::Builder::CommandBuffer commandBufferBuilder(_renderer.getDevice(), _commandPool);
    commandBufferBuilder.setLevel(VK_COMMAND_BUFFER_LEVEL_PRIMARY);
    API::Builder::Semaphore semaphoreBuilder(_renderer.getDevice());

    VkResult result{VK_SUCCESS};
    for (auto& frame : frames) {
        frame.cmdBuffers.resize(2);
        if (!semaphoreBuilder.build(frame.imageReadySemaphore, &result) ||
            !semaphoreBuilder.build(frame.allDrawsFinishedSemaphore, &result) ||
            !commandBufferBuilder.build(frame.cmdBuffers, &result)) {
            LUG_LOG.error("Window::initFramesData: Can't create frame resources: {}", result);
            return false;
        }
    }
    for (auto& acquisition : acquisitions) {
        if (!semaphoreBuilder.build(acquisition.completeSemaphore, &result)) {
            LUG_LOG.error("Window::initFramesData: Can't create acquire semaphore: {}", result);
            return false;
        }
    }

    _framesData.swap(frames);
    _acquireImageDatas.swap(acquisitions);
    _currentImageIndex = 0;
    return buildCommandBuffers();
}

bool Window::buildBeginCommandBuffer() {
    uint32_t frameDataSize = (uint32_t)_swapchain.getImages().size();

    for (uint32_t i = 0; i < frameDataSize; ++i) {
        // Build command buffer
        API::CommandBuffer& cmdBuffer = _framesData[i].cmdBuffers[0];

        if (!cmdBuffer.begin(VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT)) {
            return false;
        }

        // Presentation to dst optimal
        {
            API::CommandBuffer::CmdPipelineBarrier pipelineBarrier{};
            pipelineBarrier.imageMemoryBarriers.resize(1);
            pipelineBarrier.imageMemoryBarriers[0].srcAccessMask = 0;
            pipelineBarrier.imageMemoryBarriers[0].dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            pipelineBarrier.imageMemoryBarriers[0].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            pipelineBarrier.imageMemoryBarriers[0].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            pipelineBarrier.imageMemoryBarriers[0].image = &_swapchain.getImages()[i];

            cmdBuffer.pipelineBarrier(pipelineBarrier, VK_DEPENDENCY_BY_REGION_BIT);
        }

        // Clear the image to black
        {
            VkClearColorValue clearColor;
            std::memset(&clearColor, 0, sizeof(clearColor));

            const VkImageSubresourceRange range{
                /* range.aspectMask */ VK_IMAGE_ASPECT_COLOR_BIT,
                /* range.baseMipLevel */ 0,
                /* range.levelCount */ 1,
                /* range.baseArrayLayer*/ 0,
                /* range.layerCount */ 1
            };

            // TODO: Put this method in CommandBuffer
            vkCmdClearColorImage(
                static_cast<VkCommandBuffer>(cmdBuffer),
                static_cast<VkImage>(_swapchain.getImages()[i]),
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                &clearColor,
                1,
                &range
            );
        }

        // Dst optimal to color attachment optimal
        {
            API::CommandBuffer::CmdPipelineBarrier pipelineBarrier{};
            pipelineBarrier.imageMemoryBarriers.resize(1);
            pipelineBarrier.imageMemoryBarriers[0].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            pipelineBarrier.imageMemoryBarriers[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            pipelineBarrier.imageMemoryBarriers[0].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            pipelineBarrier.imageMemoryBarriers[0].newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            pipelineBarrier.imageMemoryBarriers[0].image = &_swapchain.getImages()[i];

            cmdBuffer.pipelineBarrier(pipelineBarrier, VK_DEPENDENCY_BY_REGION_BIT);
        }

        if (!cmdBuffer.end()) {
            return false;
        }
    }

    return true;
}

bool Window::buildEndCommandBuffer() {
    uint32_t frameDataSize = (uint32_t)_swapchain.getImages().size();

    for (uint32_t i = 0; i < frameDataSize; ++i) {
        // Build command buffer image color attachment to present
        API::CommandBuffer& cmdBuffer = _framesData[i].cmdBuffers[1];

        if (!cmdBuffer.begin(VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT)) {
            return false;
        }

        API::CommandBuffer::CmdPipelineBarrier pipelineBarrier{};
        pipelineBarrier.imageMemoryBarriers.resize(1);
        pipelineBarrier.imageMemoryBarriers[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        pipelineBarrier.imageMemoryBarriers[0].dstAccessMask = VK_ACCESS_MEMORY_READ_BIT;
        pipelineBarrier.imageMemoryBarriers[0].oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        pipelineBarrier.imageMemoryBarriers[0].newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        pipelineBarrier.imageMemoryBarriers[0].image = &_swapchain.getImages()[i];

        cmdBuffer.pipelineBarrier(pipelineBarrier, VK_DEPENDENCY_BY_REGION_BIT);

        if (!cmdBuffer.end()) {
            return false;
        }
    }

    return true;
}

bool Window::buildCommandBuffers() {
    return buildBeginCommandBuffer() && buildEndCommandBuffer();
}

bool Window::init(Window::InitInfo& initInfo) {
    _initInfo = std::move(initInfo);

    // Init the window
    if (!::lug::Window::Window::init(_initInfo.windowInitInfo)) {
        return false;
    }

    if (_initInfo.renderViewsInitInfo.size() == 0) {
        _initInfo.renderViewsInitInfo.push_back({
            {                                                   // viewport
                {                                               // offset
                    0.0f,                                       // x
                    0.0f                                        // y
                },

                {                                               // extent
                    1.0f,                                       // width
                    1.0f                                        // height
                },

                0.0f,                                           // minDepth
                1.0f                                            // maxDepth
            },
            {                                                   // scissor
                {                                               // offset
                    0.0f,                                       // x
                    0.0f                                        // y
                },
                {                                               // extent
                    1.0f,                                       // width
                    1.0f                                        // height
                }
            },
            nullptr                                             // camera
        });
    }

    return true;
}

bool Window::initRender() {
    SwapchainConfig config;
    if (!initSurface() || prepareSwapchain(config) != FrameStatus::Ready || !initPresentQueue() ||
        !buildSwapchain(config, _swapchain) || !_forwardTargets.init(_renderer.getDevice(), _swapchain.getFormat().format) ||
        !initFramesData()) {
        return false;
    }

    for (auto& renderViewInitInfo : _initInfo.renderViewsInitInfo) {
        if (!createView(renderViewInitInfo)) {
            return false;
        }
    }

    return true;
}

void Window::destroyRender() {
    if (_presentQueue) {
        _presentQueue->waitIdle();
        _presentQueue = nullptr;
        _presentQueueFamily = nullptr;
    }

    for (auto& renderView : _renderViews) {
        renderView->destroy();
    }

    _renderViews.clear();

    if (_isGuiInitialized) {
        _guiInstance.destroy();
        _isGuiInitialized = false;
    }

    _framesData.clear();
    _acquireImageDatas.clear();
    _commandPool.destroy();
    _swapchain.destroy();
    _surface.destroy();
}

} // Render
} // Vulkan
} // Graphics
} // lug
