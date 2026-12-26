#pragma once

#include "ShadowMapViewport.hpp"
#include <lug/Graphics/Vulkan/Gui.hpp>

class ShadowMapOverlay {
public:
    void toggle() { _enabled = !_enabled; }
    void draw(lug::Graphics::Vulkan::Render::Window& window, const lug::Graphics::Render::View& view,
              uint32_t frameDraws);

private:
    void drawControls();
    void drawImage(lug::Graphics::Vulkan::Render::Window& window, const lug::Graphics::Render::View& view);

    bool _enabled{true};
    lug::Math::Vec2f _displaySize{0.f, 0.f};
    lug::Graphics::Vulkan::Gui::DepthDisplay _display;
    ShadowMapViewport _viewport;
};
