#pragma once

#include "../FidelityFX.hpp"
#include <array>
#include <lug/Graphics/Render/Camera/Camera.hpp>
#include <lug/Graphics/Vulkan/API/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/API/Fence.hpp>
#include <lug/Graphics/Vulkan/Render/RenderResolution.hpp>
#include <lug/Graphics/Vulkan/Render/TemporalJitter.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

// One history per view. Create and release only while the previous submissions are idle.
class TemporalUpscaler {
public:
    TemporalUpscaler() = default;
    ~TemporalUpscaler();
    TemporalUpscaler(const TemporalUpscaler&) = delete;
    TemporalUpscaler& operator=(const TemporalUpscaler&) = delete;

    bool init(Renderer& renderer, const RenderResolution& resolution);
    bool dispatch(const API::CommandBuffer& commands, const API::Fence& completion,
                  const API::Image& scene, const API::Image& depth, const API::Image& motion, const API::Image& output,
                  const ::lug::Graphics::Render::Camera::Camera& camera, const TemporalJitter& jitter, float elapsedMs, bool reset);

private:
#if defined(LUG_ENABLE_FSR)
    const FidelityFX* _provider{nullptr};
    ffxContext _context{};
    // FSR 3.1.4 frees the next of its four view slots at the END of each dispatch.
    // Retire dispatch N-3 before recording N, independently of swapchain acquisition order.
    std::array<const API::Fence*, 3> _inFlight{};
    size_t _next{0};
#endif
};

} // Render
} // Vulkan
} // Graphics
} // lug
