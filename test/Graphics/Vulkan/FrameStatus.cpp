#include "Application.hpp"

#include <iostream>
#include <stdexcept>
#include <vector>
#include <imgui.h>
#include <lug/Graphics/Vulkan/Vulkan.hpp>

namespace {

struct Step {
    VkResult acquire{VK_SUCCESS};
    VkResult present{VK_SUCCESS};
    bool expectRebuild{false};
};

// This test owns the Vulkan dispatch table in its CTest process. Every signaled
// semaphore and every presentation still goes through the driver and validation.
class Trial {
public:
    explicit Trial(Application& app) : _app{app} {
        _steps = {{}, {VK_TIMEOUT}, {VK_NOT_READY}, {VK_ERROR_OUT_OF_DATE_KHR}};
        // Expect one rebuild for OUT_OF_DATE and one after the first suboptimal frame.
        for (int i = 0; i < 100; ++i) {
            _steps.push_back({i % 2 ? VK_SUCCESS : VK_SUBOPTIMAL_KHR,
                              i % 2 ? VK_SUBOPTIMAL_KHR : VK_SUCCESS, i < 2});
        }
        _steps.push_back({}); // Re-arm the suboptimal request.
        _steps.push_back({VK_SUCCESS, VK_SUBOPTIMAL_KHR});
        _steps.push_back({VK_SUCCESS, VK_ERROR_OUT_OF_DATE_KHR, true});
        _steps.push_back({VK_SUCCESS, VK_SUCCESS, true});

        _active = this;
        vkAcquireNextImageKHR = acquire;
        vkQueuePresentKHR = present;
        vkGetPhysicalDeviceSurfaceCapabilitiesKHR = capabilities;
    }

    ~Trial() {
        vkAcquireNextImageKHR = _acquire;
        vkQueuePresentKHR = _present;
        vkGetPhysicalDeviceSurfaceCapabilitiesKHR = _capabilities;
        _active = nullptr;
    }

    void run() {
        ImGui::GetIO().IniFilename = nullptr;
        const bool ok = _app.run();
        if (_failure) throw std::runtime_error(_failure);
        if (!ok || _index != _steps.size() || _zeroQueries != 3 || _rebuilds != 4 ||
            _presentations != 105 || !statsMatch() || !frame().guiDrawCalls || frame().sceneDrawCalls != 49) {
            throw std::runtime_error("incomplete frame status sequence");
        }
        std::cout << "PASS FrameStatus attempts=" << _index << " presents=" << _presentations
                  << " published=" << frame().frameNumber << " rebuilds=" << _rebuilds
                  << " zeroExtentDeferrals=" << _zeroQueries << " suboptimalStreak=100\n";
    }

private:
    const lug::Graphics::RenderStats::Frame& frame() const {
        return _app.getGraphics().getRenderer()->getRenderStats().frame;
    }

    bool statsMatch() const {
        return frame().frameNumber == _published && ImGui::GetFrameCount() == _presentations;
    }

    static VKAPI_ATTR VkResult VKAPI_CALL capabilities(VkPhysicalDevice device, VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR* caps) {
        auto& self = *_active;
        const auto result = self._capabilities(device, surface, caps);
        if (result == VK_SUCCESS && self._zeroNext && self._zeroQueries < 3) {
            caps->currentExtent = {0, 0};
            ++self._zeroQueries;
        } else {
            self._zeroNext = false;
        }
        return result;
    }

    static VKAPI_ATTR VkResult VKAPI_CALL acquire(VkDevice device, VkSwapchainKHR swapchain, uint64_t timeout,
                                                  VkSemaphore semaphore, VkFence fence, uint32_t* image) {
        auto& self = *_active;
        if (self._zeroNext || self._index >= self._steps.size() || !self.statsMatch() || !timeout || timeout == UINT64_MAX) {
            self._failure = "unexpected acquire, frame counters or timeout";
            return VK_ERROR_INITIALIZATION_FAILED;
        }
        const auto& step = self._steps[self._index++];
        const bool rebuilt = self._previous && swapchain != self._previous;
        if (rebuilt != step.expectRebuild) {
            self._failure = "unexpected swapchain lifetime";
            return VK_ERROR_INITIALIZATION_FAILED;
        }
        self._previous = swapchain;
        self._rebuilds += rebuilt;
        if (step.acquire != VK_SUCCESS && step.acquire != VK_SUBOPTIMAL_KHR) {
            // No image and no signal on a failed acquisition.
            self._zeroNext = step.acquire == VK_ERROR_OUT_OF_DATE_KHR;
            return step.acquire;
        }
        const auto result = self._acquire(device, swapchain, timeout, semaphore, fence, image);
        return result == VK_SUCCESS ? step.acquire : result;
    }

    static VKAPI_ATTR VkResult VKAPI_CALL present(VkQueue queue, const VkPresentInfoKHR* info) {
        auto& self = *_active;
        const auto result = self._present(queue, info);
        if (result != VK_SUCCESS) return result;
        const auto reported = self._steps[self._index - 1].present;
        ++self._presentations;
        if (reported != VK_ERROR_OUT_OF_DATE_KHR) ++self._published;
        if (self._index == self._steps.size()) self._app.close();
        return reported;
    }

    static Trial* _active;
    const PFN_vkAcquireNextImageKHR _acquire{vkAcquireNextImageKHR};
    const PFN_vkQueuePresentKHR _present{vkQueuePresentKHR};
    const PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR _capabilities{vkGetPhysicalDeviceSurfaceCapabilitiesKHR};
    Application& _app;
    std::vector<Step> _steps;
    size_t _index{0};
    VkSwapchainKHR _previous{VK_NULL_HANDLE};
    unsigned _rebuilds{0};
    int _presentations{0};
    uint64_t _published{0};
    bool _zeroNext{false};
    unsigned _zeroQueries{0};
    const char* _failure{nullptr};
};

Trial* Trial::_active = nullptr;
} // namespace

void testFrameStatus(Application& app) {
    Trial{app}.run();
}
