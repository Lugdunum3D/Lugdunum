#pragma once

#include "ShadowMapViewport.hpp"
#include <lug/Graphics/Render/Light.hpp>
#include <lug/Graphics/RenderStats.hpp>
#include <lug/Graphics/Vulkan/Gui.hpp>

class ShadowMapOverlay {
public:
    void setDefaults(const lug::Graphics::Render::DirectionalShadowSettings& settings) { _defaults = settings; }
    void toggle() { _enabled = !_enabled; }
    void setPreview(lug::Graphics::Vulkan::Gui::DepthDisplay::Mode mode, int zoom, bool showImage) {
        _display.mode = mode;
        _viewport.setZoom(zoom);
        _showImage = showImage;
    }
    void draw(lug::Graphics::Vulkan::Render::Window& window, lug::Graphics::Render::View& view,
              const lug::Graphics::RenderStats::Frame& frame, lug::Graphics::Render::Light* sun = nullptr,
              bool comparisonSupported = false);

private:
    void drawSettings(lug::Graphics::Render::Light& sun, lug::Graphics::Render::View& view);
    void drawControls();
    void drawImage(lug::Graphics::Vulkan::Render::Window& window, const lug::Graphics::Render::View& view, float maxHeight);

    bool _enabled{true};
    bool _showImage{true};
    lug::Math::Vec2f _displaySize{0.f, 0.f};
    lug::Graphics::Vulkan::Gui::DepthDisplay _display;
    ShadowMapViewport _viewport;
    lug::Graphics::Render::DirectionalShadowSettings _defaults;
    int _pendingCount{0};
    uint32_t _pendingResolution{0};
};
