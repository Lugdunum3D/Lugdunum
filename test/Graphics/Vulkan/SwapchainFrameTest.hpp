#pragma once

#include <functional>
#include <lug/Graphics/Vulkan/API/Swapchain.hpp>

class Application;
namespace lug { namespace Graphics { namespace Vulkan { namespace Render { class Window; }}}}

// Called with the device idle, while both the new and previous views are alive.
using RebindFrames = std::function<void(const lug::Graphics::Vulkan::API::Swapchain&)>;
bool replaceTestSwapchain(lug::Graphics::Vulkan::Render::Window& window, uint32_t minimum, const RebindFrames& rebind);
bool testSwapchainFrameCount(Application& app, const RebindFrames& rebind = {});
bool testForwardFrameCount(Application& app);
bool replaceBloomSwapchain(Application& app, uint32_t minimum);
