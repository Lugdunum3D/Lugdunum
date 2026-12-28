#include <gtest/gtest.h>
#include <lug/Graphics/Vulkan/Render/SwapchainStatus.hpp>

namespace lug {
namespace Graphics {
namespace {

using Vulkan::Render::SwapchainStatus;

TEST(SwapchainStatus, TemporaryUnavailabilityOnlyDefersAcquisition) {
    SwapchainStatus status;
    for (auto result : {VK_TIMEOUT, VK_NOT_READY}) {
        EXPECT_EQ(status.onAcquire(result), FrameStatus::Deferred);
        EXPECT_FALSE(status.needsRecreation());
        EXPECT_EQ(status.onPresent(result), FrameStatus::Error);
    }
}

TEST(SwapchainStatus, OutOfDateAtEitherBoundaryDefersUntilRecreation) {
    SwapchainStatus status;
    EXPECT_EQ(status.onAcquire(VK_ERROR_OUT_OF_DATE_KHR), FrameStatus::Deferred);
    EXPECT_TRUE(status.needsRecreation());
    status.recreated();
    EXPECT_FALSE(status.needsRecreation());
    EXPECT_EQ(status.onAcquire(VK_SUCCESS), FrameStatus::Ready);
    EXPECT_EQ(status.onPresent(VK_ERROR_OUT_OF_DATE_KHR), FrameStatus::Deferred);
    EXPECT_TRUE(status.needsRecreation());
}

TEST(SwapchainStatus, SuboptimalAcquisitionIsConsumedBeforeRecreation) {
    SwapchainStatus status;
    EXPECT_EQ(status.onAcquire(VK_SUBOPTIMAL_KHR), FrameStatus::Ready);
    EXPECT_FALSE(status.needsRecreation());
    EXPECT_EQ(status.onPresent(VK_SUCCESS), FrameStatus::Ready);
    EXPECT_TRUE(status.needsRecreation());
}

TEST(SwapchainStatus, RebuildsOncePerSuboptimalStreakAndHonorsExplicitResize) {
    SwapchainStatus status;
    for (int i = 0; i < 100; ++i) {
        EXPECT_EQ(status.onAcquire(i % 2 ? VK_SUBOPTIMAL_KHR : VK_SUCCESS), FrameStatus::Ready);
        EXPECT_EQ(status.onPresent(i % 2 ? VK_SUCCESS : VK_SUBOPTIMAL_KHR), FrameStatus::Ready);
        EXPECT_EQ(status.needsRecreation(), i == 0);
        if (status.needsRecreation()) status.recreated();
    }
    status.requestRecreation();
    EXPECT_TRUE(status.needsRecreation());
    status.recreated();
    EXPECT_EQ(status.onAcquire(VK_SUCCESS), FrameStatus::Ready);
    EXPECT_EQ(status.onPresent(VK_SUCCESS), FrameStatus::Ready);
    EXPECT_FALSE(status.needsRecreation());
    EXPECT_EQ(status.onAcquire(VK_SUBOPTIMAL_KHR), FrameStatus::Ready);
    EXPECT_EQ(status.onPresent(VK_SUBOPTIMAL_KHR), FrameStatus::Ready);
    EXPECT_TRUE(status.needsRecreation());
}

TEST(SwapchainStatus, UnexpectedResultsRemainFatal) {
    for (auto result : {VK_ERROR_DEVICE_LOST, VK_ERROR_SURFACE_LOST_KHR, VK_ERROR_OUT_OF_DEVICE_MEMORY, VK_INCOMPLETE}) {
        SwapchainStatus status;
        EXPECT_EQ(status.onAcquire(result), FrameStatus::Error);
        EXPECT_EQ(status.onPresent(result), FrameStatus::Error);
        EXPECT_FALSE(status.needsRecreation());
    }
}

} // namespace
} // Graphics
} // lug
