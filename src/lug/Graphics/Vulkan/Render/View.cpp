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

    _presentQueue = presentQueue;
    return initFrameData(imageViews.size());
}

bool View::initFrameData(size_t count) {
    std::vector<API::Semaphore> next(count);
    API::Builder::Semaphore semaphoreBuilder(_renderer.getDevice());
    for (auto& semaphore : next) {
        VkResult result{VK_SUCCESS};
        if (!semaphoreBuilder.build(semaphore, &result)) {
            LUG_LOG.error("View::initFrameData: Can't create semaphore: {}", result);
            return false;
        }
    }
    _drawCompleteSemaphores.swap(next);
    return true;
}

bool View::render(::lug::Graphics::Render::FrameScenes& scenes, const API::Semaphore& imageReadySemaphore,
                  uint32_t currentImageIndex) {
    const auto start = std::chrono::steady_clock::now();
    const auto& cameraNode = *_camera->getParent();
    const auto& scene = scenes.getOrExtract(cameraNode.getScene());
    const auto frustum = getLiveCullingFrustum();
    scene.computeVisibility(isFrustumFrozen() ? _frozenFrustum : frustum, _visibility);
    _renderQueue.build(scene, _visibility, frustum, _renderer);
    _visibility.stats.candidateLights = scene.getLights().size();
    _visibility.stats.culledLights = scene.getLights().size() - _renderQueue.getLights().size();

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
    _drawCompleteSemaphores.clear();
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
