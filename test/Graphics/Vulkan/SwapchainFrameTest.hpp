#pragma once

#include <functional>
#include <lug/Graphics/Vulkan/API/Swapchain.hpp>

class Application;

// Called with the device idle, while both the new and previous views are alive.
using RebindFrames = std::function<void(const lug::Graphics::Vulkan::API::Swapchain&)>;
bool testSwapchainFrameCount(Application& app, const RebindFrames& rebind = {});
bool testForwardFrameCount(Application& app);
