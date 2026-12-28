#pragma once

#include <vector>

#include <lug/Graphics/Export.hpp>
#include <lug/Graphics/Vulkan/API/Image.hpp>
#include <lug/Graphics/Vulkan/API/ImageView.hpp>
#include <lug/Graphics/Vulkan/Vulkan.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace API {

namespace Builder {
class Swapchain;
} // Builder

class Device;
class Queue;
class RenderPass;

class LUG_GRAPHICS_API Swapchain {
    friend class Builder::Swapchain;

public:
    Swapchain() = default;

    Swapchain(const Swapchain&) = delete;
    Swapchain(Swapchain&& Swapchain);

    Swapchain& operator=(const Swapchain&) = delete;
    Swapchain& operator=(Swapchain&& Swapchain);

    ~Swapchain();

    explicit operator VkSwapchainKHR() const {
        return _swapchain;
    }

    void destroy();

    VkResult getNextImage(uint32_t* imageIndex, VkSemaphore semaphore, uint64_t timeoutNs) const;
    VkResult present(const Queue* presentQueue, uint32_t imageIndex, VkSemaphore semaphore = VK_NULL_HANDLE) const;

    const std::vector<Image>& getImages() const;
    const std::vector<ImageView>& getImagesViews() const;

    const VkSurfaceFormatKHR& getFormat() const;
    const VkExtent2D& getExtent() const;

private:
    explicit Swapchain(VkSwapchainKHR swapchain, const Device* device, const VkSurfaceFormatKHR& swapchainFormat, const VkExtent2D& extent);

    bool init(VkImageUsageFlags usage);

private:
    VkSwapchainKHR _swapchain{VK_NULL_HANDLE};
    const Device* _device{nullptr};

    std::vector<Image> _images;
    std::vector<ImageView> _imagesViews;

    VkSurfaceFormatKHR _format;
    VkExtent2D _extent;
};

#include <lug/Graphics/Vulkan/API/Swapchain.inl>

} // API
} // Vulkan
} // Graphics
} // lug
