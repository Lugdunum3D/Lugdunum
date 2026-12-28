#include <gtest/gtest.h>
#include <lug/Graphics/Vulkan/Render/SwapchainChanges.hpp>
#include <lug/Graphics/Vulkan/Render/SwapchainConfig.hpp>

namespace lug {
namespace Graphics {
namespace {

using Vulkan::Render::SwapchainConfig;
using Vulkan::Render::SwapchainChanges;

TEST(SwapchainChanges, OnlySurfaceFormatChangesRequireRendererReinitialization) {
    const SwapchainChanges::Properties before{{1280, 720}, 3, {VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR}};
    for (unsigned mask = 0; mask < 8; ++mask) {
        SCOPED_TRACE(mask);
        auto after = before;
        if (mask & 1) { ++after.extent.width; }
        if (mask & 2) { ++after.imageCount; }
        if (mask & 4) { after.format.format = VK_FORMAT_R8G8B8A8_UNORM; }
        const auto changes = SwapchainChanges::between(before, after);
        EXPECT_EQ(bool(mask & 1), changes.extentChanged);
        EXPECT_EQ(bool(mask & 2), changes.imageCountChanged);
        EXPECT_EQ(bool(mask & 4), changes.formatChanged);
        EXPECT_EQ(bool(mask & 4), changes.requiresRendererReinitialization());
    }

    auto after = before;
    ++after.extent.height;
    EXPECT_TRUE(SwapchainChanges::between(before, after).extentChanged);
    after = before;
    after.format.colorSpace = VK_COLOR_SPACE_DISPLAY_P3_NONLINEAR_EXT;
    EXPECT_TRUE(SwapchainChanges::between(before, after).formatChanged);
    EXPECT_TRUE(SwapchainChanges::between(before, after).requiresRendererReinitialization());
}

TEST(SwapchainChanges, TracksSuccessiveImageCountsIndependentlyOfExtent) {
    SwapchainChanges::Properties current{{640, 480}, 3, {VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR}};
    for (auto count : {3u, 2u, 3u, 4u, 2u, 4u, 3u}) {
        auto next = current;
        next.imageCount = count;
        const auto changes = SwapchainChanges::between(current, next);
        EXPECT_EQ(current.imageCount != count, changes.imageCountChanged);
        EXPECT_FALSE(changes.requiresRendererReinitialization());
        EXPECT_FALSE(changes.formatChanged);
        EXPECT_FALSE(changes.extentChanged);
        current = next;
    }
}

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
