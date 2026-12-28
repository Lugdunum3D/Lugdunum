inline const API::Swapchain& Window::getSwapchain() const {
    return _swapchain;
}

inline uint16_t Window::getWidth() const {
    // Viewports and ImGui must match the negotiated extent, even on a clamped surface.
    return _mode.width && static_cast<VkSwapchainKHR>(_swapchain)
        ? static_cast<uint16_t>(_swapchain.getExtent().width) : _mode.width;
}

inline uint16_t Window::getHeight() const {
    return _mode.height && static_cast<VkSwapchainKHR>(_swapchain)
        ? static_cast<uint16_t>(_swapchain.getExtent().height) : _mode.height;
}
