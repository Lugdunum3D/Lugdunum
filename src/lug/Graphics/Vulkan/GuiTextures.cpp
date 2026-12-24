#include <lug/Graphics/Vulkan/Gui.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>
#include <imgui.h>
#include <cstring>

namespace lug {
namespace Graphics {
namespace Vulkan {

bool Gui::createTexture(AtlasTexture& texture, uint32_t width, uint32_t height) {
    auto& device = _renderer.getDevice();
    API::Builder::Image image(device);
    image.setExtent({width, height, 1});
    image.setPreferedFormats({VK_FORMAT_R8G8B8A8_UNORM});
    image.setFeatureFlags(VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT);
    image.setUsage(VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
    image.setQueueFamilyIndices({_graphicQueue->getQueueFamily()->getIdx()});

    API::Builder::DeviceMemory memory(device);
    memory.setMemoryFlags(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (!image.build(texture.image) || !memory.addImage(texture.image) || !memory.build(texture.memory)) {
        return false;
    }

    API::Builder::ImageView view(device, texture.image);
    view.setFormat(texture.image.getFormat());
    return view.build(texture.view);
}

bool Gui::updateTextures(FrameData& frame) {
    auto* requests = ImGui::GetDrawData()->Textures;
    if (!requests) {
        return true;
    }

    // Pack the changed rectangles into a single upload buffer for this swapchain image.
    VkDeviceSize total = 0;
    for (auto* tex : *requests) {
        if (tex->Status == ImTextureStatus_WantDestroy) {
            _textures.erase(tex->GetTexID());
            tex->SetTexID(ImTextureID_Invalid);
            tex->SetStatus(ImTextureStatus_Destroyed);
        } else if (tex->Status == ImTextureStatus_WantCreate) {
            if (tex->Format != ImTextureFormat_RGBA32) {
                LUG_LOG.error("Gui: expected a four-channel texture");
                return false;
            }
            auto texture = std::make_shared<AtlasTexture>();
            if (!createTexture(*texture, static_cast<uint32_t>(tex->Width), static_cast<uint32_t>(tex->Height))) {
                LUG_LOG.error("Gui: failed to create the font atlas");
                return false;
            }
            tex->SetTexID(reinterpret_cast<ImTextureID>(texture.get()));
            _textures.emplace(tex->GetTexID(), std::move(texture));
            total += static_cast<VkDeviceSize>(tex->Width) * tex->Height * 4;
        } else if (tex->Status == ImTextureStatus_WantUpdates) {
            total += static_cast<VkDeviceSize>(tex->UpdateRect.w) * tex->UpdateRect.h * 4;
        }
    }

    // ImGui may retire an atlas while earlier frames are still sampling it.
    for (const auto& entry : _textures) {
        frame.textures.push_back(entry.second);
    }
    if (total == 0) {
        return true;
    }
    if (!ensureBuffer(frame.uploads, total, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) {
        return false;
    }

    VkDeviceSize offset = 0;
    for (auto* tex : *requests) {
        const bool create = tex->Status == ImTextureStatus_WantCreate;
        if (!create && tex->Status != ImTextureStatus_WantUpdates) {
            continue;
        }
        const auto it = _textures.find(tex->GetTexID());
        if (it == _textures.end()) {
            LUG_LOG.error("Gui: missing texture for update");
            return false;
        }
        const auto& image = it->second->image;
        const int x = create ? 0 : tex->UpdateRect.x;
        const int y = create ? 0 : tex->UpdateRect.y;
        const int width = create ? tex->Width : tex->UpdateRect.w;
        const int height = create ? tex->Height : tex->UpdateRect.h;
        const size_t rowBytes = static_cast<size_t>(width) * 4;
        auto* dst = static_cast<unsigned char*>(frame.uploads.data) + offset;
        for (int row = 0; row < height; ++row) {
            std::memcpy(dst + row * rowBytes, tex->GetPixelsAt(x, y + row), rowBytes);
        }

        API::CommandBuffer::CmdPipelineBarrier barrier{};
        barrier.imageMemoryBarriers.resize(1);
        auto& transition = barrier.imageMemoryBarriers.front();
        transition.image = &image;
        transition.srcAccessMask = create ? 0 : VK_ACCESS_SHADER_READ_BIT;
        transition.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        transition.oldLayout = create ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        transition.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        frame.commandBuffer.pipelineBarrier(barrier, 0,
            create ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT);

        VkBufferImageCopy copy{};
        copy.bufferOffset = offset;
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageOffset = {x, y, 0};
        copy.imageExtent = {static_cast<uint32_t>(width), static_cast<uint32_t>(height), 1};
        vkCmdCopyBufferToImage(static_cast<VkCommandBuffer>(frame.commandBuffer),
            static_cast<VkBuffer>(frame.uploads.buffer), static_cast<VkImage>(image),
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

        transition.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        transition.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        transition.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        transition.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        frame.commandBuffer.pipelineBarrier(barrier, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        offset += rowBytes * height;
        tex->SetStatus(ImTextureStatus_OK);
    }
    return true;
}

} // Vulkan
} // Graphics
} // lug
