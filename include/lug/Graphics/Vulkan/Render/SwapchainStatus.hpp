#pragma once

#include <lug/Graphics/FrameStatus.hpp>
#include <lug/Graphics/Vulkan/Vulkan.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

// Lives with the window so replacing a swapchain does not reset a SUBOPTIMAL streak.
class SwapchainStatus {
public:
    void requestRecreation() { _recreate = true; }
    bool needsRecreation() const { return _recreate; }
    void recreated() { _recreate = false; }

    FrameStatus onAcquire(VkResult result) {
        switch (result) {
        case VK_SUCCESS:
        case VK_SUBOPTIMAL_KHR:
            // Both results signal the acquire semaphore. Consume it before rebuilding.
            _acquiredSuboptimal = result == VK_SUBOPTIMAL_KHR;
            return FrameStatus::Ready;
        case VK_ERROR_OUT_OF_DATE_KHR:
            requestRecreation();
            return FrameStatus::Deferred;
        case VK_TIMEOUT:
        case VK_NOT_READY:
            return FrameStatus::Deferred;
        default:
            return FrameStatus::Error;
        }
    }

    FrameStatus onPresent(VkResult result) {
        if (result == VK_ERROR_OUT_OF_DATE_KHR) {
            requestRecreation();
            return FrameStatus::Deferred;
        }
        if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
            return FrameStatus::Error;
        }

        // Try once per streak. Only a fully optimal frame re-arms this request.
        const bool suboptimal = _acquiredSuboptimal || result == VK_SUBOPTIMAL_KHR;
        if (suboptimal && !_wasSuboptimal) {
            requestRecreation();
        }
        _wasSuboptimal = suboptimal;
        return FrameStatus::Ready;
    }

private:
    bool _recreate{false};
    bool _acquiredSuboptimal{false};
    bool _wasSuboptimal{false};
};

} // Render
} // Vulkan
} // Graphics
} // lug
