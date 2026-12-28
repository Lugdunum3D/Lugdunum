#include <gtest/gtest.h>
#include <lug/Graphics/Vulkan/Render/SwapchainConfig.hpp>

namespace lug {
namespace Graphics {
namespace {

using Vulkan::Render::SwapchainConfig;

VkSurfaceCapabilitiesKHR surface() {
    VkSurfaceCapabilitiesKHR caps{};
    caps.minImageCount = 2;
    caps.maxImageCount = 0; // No explicit upper limit.
    caps.currentExtent = {UINT32_MAX, UINT32_MAX};
    caps.minImageExtent = {1, 1};
    caps.maxImageExtent = {4096, 2048};
    caps.supportedUsageFlags = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    caps.currentTransform = VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR;
    caps.supportedTransforms = caps.currentTransform | VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    return caps;
}

TEST(SwapchainConfig, UsesFixedSurfaceExtentEvenWhenWindowSizeLags) {
    auto caps = surface();
    caps.currentExtent = {853, 481};
    SwapchainConfig config;
    ASSERT_EQ(config.select(caps, {1280, 720}, false), FrameStatus::Ready);
    EXPECT_EQ(config.extent.width, 853u);
    EXPECT_EQ(config.extent.height, 481u);
    EXPECT_EQ(config.transform, VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR);
    caps.supportedTransforms = caps.currentTransform;
    ASSERT_EQ(config.select(caps, {1280, 720}, false), FrameStatus::Ready);
    EXPECT_EQ(config.transform, caps.currentTransform);
}

TEST(SwapchainConfig, ClampsVariableExtentPerAxisAndAcceptsOnePixel) {
    auto caps = surface();
    SwapchainConfig config;
    ASSERT_EQ(config.select(caps, {1, 1}, false), FrameStatus::Ready);
    EXPECT_EQ(config.extent.width, 1u);
    EXPECT_EQ(config.extent.height, 1u);
    caps.minImageExtent = {80, 60};
    ASSERT_EQ(config.select(caps, {5, 8000}, false), FrameStatus::Ready);
    EXPECT_EQ(config.extent.width, 80u);
    EXPECT_EQ(config.extent.height, 2048u);
    ASSERT_EQ(config.select(caps, {8192, 1}, false), FrameStatus::Ready);
    EXPECT_EQ(config.extent.width, 4096u);
    EXPECT_EQ(config.extent.height, 60u);
}

TEST(SwapchainConfig, DefersZeroSizedWindowOrSurfaceBeforeClamping) {
    SwapchainConfig config;
    for (auto size : {VkExtent2D{0, 0}, VkExtent2D{0, 37}, VkExtent2D{41, 0}}) {
        auto caps = surface();
        ASSERT_EQ(config.select(caps, {1, 1}, false), FrameStatus::Ready);
        EXPECT_EQ(config.select(caps, size, false), FrameStatus::Deferred);
        EXPECT_EQ(config.minImageCount, 0u);
        caps.currentExtent = size;
        EXPECT_EQ(config.select(caps, {400, 300}, false), FrameStatus::Deferred);
        caps = surface();
        caps.maxImageExtent = size;
        EXPECT_EQ(config.select(caps, {400, 300}, false), FrameStatus::Deferred);
    }
}

TEST(SwapchainConfig, PrefersThreeImagesWithinSupportedBounds) {
    auto caps = surface();
    SwapchainConfig config;
    for (uint32_t min = 1; min <= 5; ++min) {
        for (uint32_t max = 0; max <= 5; ++max) {
            caps.minImageCount = min;
            caps.maxImageCount = max;
            const auto status = config.select(caps, {1280, 720}, false);
            if (max && min > max) {
                EXPECT_EQ(status, FrameStatus::Error);
            } else {
                ASSERT_EQ(status, FrameStatus::Ready);
                EXPECT_EQ(config.minImageCount, min > 3 ? min : max && max < 3 ? max : 3u);
            }
        }
    }
}

TEST(SwapchainConfig, RequiresClearAndRenderingButReadbackIsOptional) {
    auto caps = surface();
    const auto required = caps.supportedUsageFlags;
    SwapchainConfig config;
    ASSERT_EQ(config.select(caps, {320, 240}, true), FrameStatus::Ready);
    EXPECT_EQ(config.usage, required);
    caps.supportedUsageFlags |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    ASSERT_EQ(config.select(caps, {320, 240}, false), FrameStatus::Ready);
    EXPECT_EQ(config.usage, required);
    ASSERT_EQ(config.select(caps, {320, 240}, true), FrameStatus::Ready);
    EXPECT_EQ(config.usage, required | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    for (auto usage : {VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT}) {
        caps.supportedUsageFlags = usage;
        EXPECT_EQ(config.select(caps, {320, 240}, false), FrameStatus::Error);
    }
}

TEST(SwapchainConfig, RejectsInconsistentAndUnrepresentableSurfaces) {
    auto caps = surface();
    SwapchainConfig config;
    caps.minImageExtent.width = caps.maxImageExtent.width + 1;
    EXPECT_EQ(config.select(caps, {800, 600}, false), FrameStatus::Error);
    caps = surface();
    caps.currentExtent = {5000, 1000};
    EXPECT_EQ(config.select(caps, {800, 600}, false), FrameStatus::Error);
    caps.maxImageExtent.width = caps.currentExtent.width = 65536;
    EXPECT_EQ(config.select(caps, {800, 600}, false), FrameStatus::Error);
}

} // namespace
} // Graphics
} // lug
