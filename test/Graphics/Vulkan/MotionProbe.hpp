#pragma once

#include <stdexcept>
#include <lug/Graphics/Vulkan/API/Builder/CommandBuffer.hpp>
#include <lug/Graphics/Vulkan/API/Builder/Fence.hpp>
#include <lug/Graphics/Vulkan/API/Queue.hpp>
#include <lug/Graphics/Vulkan/Render/ImageReadback.hpp>
#include <lug/Graphics/Vulkan/Render/Technique/Forward.hpp>
#include <lug/Graphics/Vulkan/Render/View.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

// Read the just-submitted attachment on the graphics queue, without a persistent engine probe.
struct MotionProbe {
    static TemporalJitter jitter(View& view) {
        return static_cast<Technique::Forward&>(*view.getRenderTechnique())._jitter;
    }

    static ImageReadback::Pixels read(Renderer& renderer, View& view, bool scene = false) {
        auto& forward = static_cast<Technique::Forward&>(*view.getRenderTechnique());
        auto& device = renderer.getDevice();
        const auto& window = *renderer.getRenderWindow();
        const auto index = &window.getCurrentImage() - window.getSwapchain().getImages().data();
        const auto& fb = forward._framesData.at(index).framebuffer;
        const auto& image = scene ? fb.sceneImage.image : fb.glowImage.image;
        if (!(image.getFormat() == (scene ? VK_FORMAT_R16G16B16A16_SFLOAT : VK_FORMAT_R16G16_SFLOAT))) throw std::runtime_error("Motion readback failed");
        API::CommandBuffer commands;
        API::Builder::CommandBuffer builder(device, forward._graphicsCommandPool);
        API::Fence fence;
        API::Builder::Fence fenceBuilder(device);
        ImageReadback readback(device);
        const ImageReadback::Access write{VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
        if (!(builder.build(commands) && commands.begin() && fenceBuilder.build(fence))) throw std::runtime_error("Motion readback failed");
        if (!(readback.record(commands, image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, write, write))) throw std::runtime_error("Motion readback failed");
        if (!(commands.end() && forward._graphicsQueue->submit(commands, {}, {}, {}, static_cast<VkFence>(fence)))) throw std::runtime_error("Motion readback failed");
        readback.submitted(fence);
        ImageReadback::Pixels pixels;
        if (!(fence.wait() && readback.tryRead(pixels) == VK_SUCCESS)) throw std::runtime_error("Motion readback failed");
        return pixels;
    }
};

} // Render
} // Vulkan
} // Graphics
} // lug
