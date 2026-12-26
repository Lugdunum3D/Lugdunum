#include <lug/Graphics/Vulkan/Render/View.hpp>

#include <algorithm>

#include <chrono>
#include <lug/Graphics/Scene/Node.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Semaphore.hpp>
#include <lug/Graphics/Vulkan/Render/Technique/Forward.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

View::View(Renderer& renderer, const ::lug::Graphics::Render::Target* renderTarget) : ::lug::Graphics::Render::View(renderTarget), _renderer(renderer) {}

bool View::init(
    View::InitInfo& initInfo,
    const API::Queue* presentQueue,
    const std::vector<API::ImageView>& imageViews) {
    ::lug::Graphics::Render::View::init(initInfo);

    if (_renderer.getInfo().renderTechnique == lug::Graphics::Render::Technique::Type::Forward) {
        _renderTechnique = std::make_unique<Render::Technique::Forward>(_renderer, *this);
    }

    if (_renderTechnique && !_renderTechnique->init(imageViews)) {
        LUG_LOG.warn("View::init: Failed to init render technique");
        return false;
    }

    _drawCompleteSemaphores.resize(imageViews.size());

    API::Builder::Semaphore semaphoreBuilder(_renderer.getDevice());

    // Work complete semaphores
    for (uint32_t i = 0; i < imageViews.size(); ++i) {
        VkResult result{VK_SUCCESS};
        if (!semaphoreBuilder.build(_drawCompleteSemaphores[i], &result)) {
            LUG_LOG.error("View::init: Can't create semaphore: {}", result);
            return false;
        }
    }

    _presentQueue = presentQueue;

    return true;
}

bool View::render(::lug::Graphics::Render::FrameScenes& scenes, const API::Semaphore& imageReadySemaphore,
                  uint32_t currentImageIndex) {
    const auto start = std::chrono::steady_clock::now();
    const auto& cameraNode = *_camera->getParent();
    const auto& scene = scenes.getOrExtract(cameraNode.getScene());
    scene.computeVisibility(getCullingFrustum(), _visibility);
    _renderQueue.build(scene, _visibility, cameraNode.getAbsolutePosition(), _renderer);

    // The first view of each scene pays for extraction. Keep the existing frame total.
    const auto elapsed = std::chrono::steady_clock::now() - start;
    _visibility.stats.queueBuildTimeMs = std::chrono::duration<float, std::milli>(elapsed).count();
    _renderer.getCurrentFrameStats().culling += _visibility.stats;
    updateShadowCascade(scene);
    return _renderTechnique->render(scene, _renderQueue, imageReadySemaphore,
                                    _drawCompleteSemaphores[currentImageIndex], currentImageIndex);
}

void View::destroy() {
    _renderTechnique.reset();
}

bool View::endFrame() {
    _renderQueue.clear();
    _renderer.isBloomDirty(false);

    return true;
}

VkSurfaceFormatKHR View::getFormat() const {
    return static_cast<const Render::Window*>(_renderTarget)->getSwapchain().getFormat();
}

} // Render
} // Vulkan
} // Graphics
} // lug
