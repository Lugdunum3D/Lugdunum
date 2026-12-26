#pragma once

#include <cstddef>
#include <memory>
#include <vector>

#include <lug/Graphics/Vulkan/API/DeviceMemory.hpp>
#include <lug/Graphics/Vulkan/API/Image.hpp>
#include <lug/Graphics/Vulkan/API/ImageView.hpp>
#include <lug/Graphics/Vulkan/API/Sampler.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

/// One view's shadow targets. Their extent is independent of the window and MSAA.
class ShadowMapPass final {
public:
    static std::unique_ptr<ShadowMapPass> create(const API::Device& device, uint32_t resolution, std::size_t frameCount);

    ShadowMapPass(const ShadowMapPass&) = delete;
    ShadowMapPass& operator=(const ShadowMapPass&) = delete;

private:
    explicit ShadowMapPass(std::size_t frameCount) : _frames(frameCount) {}

    struct Frame {
        API::Image depth;
        API::ImageView attachment;
        API::ImageView sampledArray;
    };

    // Views reference their image and images reference the shared allocation.
    // Keep their addresses stable and release them in reverse dependency order.
    API::DeviceMemory _memory;
    std::vector<Frame> _frames;
    API::Sampler _sampler;
};

} // Render
} // Vulkan
} // Graphics
} // lug
