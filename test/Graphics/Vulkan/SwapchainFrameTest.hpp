#pragma once

#include <functional>
#include <string>
#include <lug/Graphics/Vulkan/API/Swapchain.hpp>
#include <lug/Graphics/Vulkan/Render/ImageReadback.hpp>

class Application;
namespace lug { namespace Graphics { namespace Vulkan { namespace Render {
class Window;
ImageReadback::Pixels captureGuiFrame(Window& window, ImageReadback& readback);
}}}}

// Called with the device idle, while both the new and previous views are alive.
using RebindFrames = std::function<void(const lug::Graphics::Vulkan::API::Swapchain&)>;
bool replaceTestSwapchain(lug::Graphics::Vulkan::Render::Window& window, uint32_t minimum, const RebindFrames& rebind);
bool testSwapchainFrameCount(Application& app, const RebindFrames& rebind = {});
bool testForwardFrameCount(Application& app);
void testTinyTemporalInput(Application& app);
void testJitter(Application& app, const std::function<void()>& draw);
void testMotion(Application& app, const std::function<void()>& draw, const std::string& directory);
void testForwardResolution(Application& app, const std::function<void()>& draw);
void testHdrPresentation(Application& app, const char* title, const std::string& exportDirectory);
bool replaceBloomSwapchain(Application& app, uint32_t minimum);

// An explicit minimum drives surface negotiation in windowed tests only.
// Without a resize or restore, inject an OUT_OF_DATE acquisition.
struct SwapchainStep {
    uint32_t minimum{};
    uint32_t width{}, height{};
    bool restore{};
};

// Returns with one real image acquired, ready for the sample's normal endFrame.
void beginSwapchainFrame(Application& app, const char* title, const SwapchainStep& step);
void testSwapchainRebuildFailure(Application& app);
int testSwapchainEndurance(char* argv[], bool sponza);
