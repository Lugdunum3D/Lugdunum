#pragma once

#include <lug/Graphics/Export.hpp>
#include <lug/Graphics/Render/FrameScenes.hpp>
#include <lug/Graphics/Render/View.hpp>
#include <lug/Graphics/Vulkan/API/Semaphore.hpp>
#include <lug/Graphics/Vulkan/Render/Queue.hpp>
#include <lug/Graphics/Vulkan/Render/Technique/Technique.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {

namespace API {
class DescriptorPool;
class Queue;
} // API

class Renderer;

namespace Render {

class LUG_GRAPHICS_API View final : public ::lug::Graphics::Render::View {
public:
    View(Renderer& renderer, const ::lug::Graphics::Render::Target* renderTarget);

    View(const View&) = delete;
    View(View&&) = delete;

    View& operator=(const View&) = delete;
    View& operator=(View&&) = delete;

    ~View() = default;

    bool init(View::InitInfo& initInfo,
                const API::Queue* presentQueue,
                const std::vector<API::ImageView>& imageViews);

    bool render(::lug::Graphics::Render::FrameScenes& scenes, const API::Semaphore& imageReadySemaphore,
                uint32_t currentImageIndex);
    void destroy() override final;
    bool endFrame() override final;

    Technique::Technique* getRenderTechnique();
    const API::Semaphore& getDrawCompleteSemaphore(uint32_t currentImageIndex) const;

    VkSurfaceFormatKHR getFormat() const;

    // Disable per-fragment selection without changing the camera's light list.
    void setForwardPlusEnabled(bool enabled) { _forwardPlus = enabled; }
    bool isForwardPlusEnabled() const { return _forwardPlus; }

private:
    friend class Window;
    friend struct SwapchainFrameTest;
    bool initFrameData(size_t count);

private:
    Renderer& _renderer;
    std::unique_ptr<Technique::Technique> _renderTechnique{nullptr};

    std::vector<API::Semaphore> _drawCompleteSemaphores;
    const API::Queue* _presentQueue{nullptr};

    ::lug::Graphics::Render::Visibility _visibility;
    Render::Queue _renderQueue;
    bool _forwardPlus{true};
};

#include <lug/Graphics/Vulkan/Render/View.inl>

} // Render
} // Vulkan
} // Graphics
} // lug
