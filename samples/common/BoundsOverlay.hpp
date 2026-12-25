#pragma once

#include <lug/Graphics/Render/View.hpp>
#include <lug/Graphics/Scene/Node.hpp>

// Draw the world-space bounds independently of the sample's statistics window.
class BoundsOverlay {
public:
    void toggle() { _enabled = !_enabled; }
    void drawControls(const lug::Graphics::Render::View& view);
    void draw(const lug::Graphics::Scene::Node& root, const lug::Graphics::Render::View& view);

private:
    bool _enabled{false};
    bool _showFrustum{true};
    bool _culledOnly{false};
    int _mode{0};
    int _coloring{0};
    int _selected{0};
    float _color[4]{0.14f, 1.0f, 0.76f, 0.65f};
    float _width{1.0f};

    int _total{0};
    int _invalid{0};
    int _segments{0};
};
