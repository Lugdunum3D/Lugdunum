#include "ShadowMapOverlay.hpp"

#include <algorithm>
#include <imgui.h>
#include <lug/Graphics/Vulkan/Render/Window.hpp>

namespace {
using Mode = lug::Graphics::Vulkan::Gui::DepthDisplay::Mode;
const ImVec4 accent{0.29f, 0.86f, 0.76f, 1.f};

void drawProjection(const lug::Graphics::Render::ShadowCascade& cascade) {
    if (!ImGui::CollapsingHeader("Projection", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    const auto size = cascade.projectionBounds.getSize();
    ImGui::Text("Camera near / far    %.2f  /  %.2f", cascade.splitNear, cascade.splitFar);
    ImGui::SetItemTooltip("Camera slice covered by this directional shadow map.");
    ImGui::Text("Light near / far     %.2f  /  %.2f", cascade.lightNear, cascade.lightFar);
    ImGui::SetItemTooltip("The near plane can extend toward the light to include off-camera casters.");
    ImGui::Text("World units / texel  %.4f  x  %.4f", size.x() / cascade.mapResolution, size.y() / cascade.mapResolution);
    ImGui::Text("Stabilization        %s", cascade.stabilized ? "On" : "Off");
}
} // namespace

void ShadowMapOverlay::drawControls() {
    const char* modes[] = {"Raw depth", "Inverted depth", "Contrast", "False color"};
    int mode = static_cast<int>(_display.mode);
    const float width = ImGui::GetContentRegionAvail().x;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Mode");
    ImGui::SameLine(70.f);
    ImGui::SetNextItemWidth(width - 134.f);
    if (ImGui::Combo("##Mode", &mode, modes, IM_ARRAYSIZE(modes))) {
        _display.mode = static_cast<Mode>(mode);
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset", {64.f, 0.f})) {
        _display = {};
        _viewport = {};
    }

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Zoom");
    ImGui::SameLine(70.f);
    const auto zoomButton = [this](const char* label, int zoom) {
        const bool selected = _viewport.zoom() == zoom;
        if (selected) {
            ImGui::PushStyleColor(ImGuiCol_Button, {0.10f, 0.44f, 0.40f, 1.f});
        }
        if (ImGui::Button(label, {36.f, 0.f})) {
            _viewport.setZoom(zoom);
        }
        if (selected) {
            ImGui::PopStyleColor();
        }
        ImGui::SameLine();
    };
    zoomButton("1x", 1);
    zoomButton("2x", 2);
    zoomButton("4x", 4);
    if (_display.mode == Mode::FalseColor) {
        ImGui::TextColored({1.f, 0.43f, 0.27f, 1.f}, "Near");
        ImGui::SameLine();
        ImGui::TextColored({0.36f, 0.75f, 1.f, 1.f}, "Far");
    } else {
        ImGui::TextDisabled(_display.mode == Mode::Raw ? "Near = black" : "Near = white");
    }

    if (_display.mode == Mode::Contrast || _display.mode == Mode::FalseColor) {
        ImGui::PushItemWidth(width - 88.f);
        ImGui::SliderFloat("Contrast", &_display.contrast, 0.25f, 8.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Brightness", &_display.brightness, -1.f, 1.f, "%+.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::PopItemWidth();
    }
}

void ShadowMapOverlay::drawImage(lug::Graphics::Vulkan::Render::Window& window, const lug::Graphics::Render::View& view) {
    const float side = std::max(1.f, ImGui::GetContentRegionAvail().x);
    ImGui::InvisibleButton("##Depth", {side, side});
    const auto lo = ImGui::GetItemRectMin();
    const auto hi = ImGui::GetItemRectMax();
    const bool hovered = ImGui::IsItemHovered();
    const auto& io = ImGui::GetIO();
    if (_viewport.zoom() > 1 && (hovered || ImGui::IsItemActive())) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
            _viewport.drag(io.MouseDelta.x / side, io.MouseDelta.y / side);
        }
    }

    if (_showImage && ImGui::IsItemVisible()) {
        const auto& uv = _viewport.origin();
        const float span = _viewport.span();
        ImGui::GetWindowDrawList()->AddImage(window.getShadowMapTextureId(view, _display), lo, hi,
                                            {uv.x(), uv.y()}, {uv.x() + span, uv.y() + span});
    }
    if (hovered) {
        const auto texel = _viewport.texel((io.MousePos.x - lo.x + 0.5f) / side, (io.MousePos.y - lo.y + 0.5f) / side,
                                           view.getShadowCascade().mapResolution);
        ImGui::TextColored(accent, "Texel  %d, %d", texel.x(), texel.y());
    } else {
        ImGui::TextDisabled("Hover for texel");
    }
    ImGui::SameLine(165.f);
    ImGui::TextDisabled(_viewport.zoom() > 1 ? "Drag to pan" : "Zoom to pan");
}

void ShadowMapOverlay::draw(lug::Graphics::Vulkan::Render::Window& window, const lug::Graphics::Render::View& view,
                            uint32_t frameDraws) {
    if (!_enabled) {
        return;
    }
    const auto size = ImGui::GetIO().DisplaySize;
    const float width = std::max(306.f, std::min({400.f, size.x * 0.4f, size.y - 306.f}));
    // Anchor on resize, but allow dragging the inspector between resizes.
    if (_displaySize.x() != size.x || _displaySize.y() != size.y) {
        ImGui::SetNextWindowPos({size.x - 12.f, 12.f}, ImGuiCond_Always, {1.f, 0.f});
        _displaySize = {size.x, size.y};
    }
    ImGui::SetNextWindowSizeConstraints({width, 0.f}, {width, std::max(80.f, size.y - 24.f)});
    ImGui::SetNextWindowBgAlpha(0.94f);
    if (ImGui::Begin("Shadow Map Inspector", &_enabled, ImGuiWindowFlags_AlwaysAutoResize)) {
        const auto& cascade = view.getShadowCascade();
        if (cascade.isValid() && cascade.mapResolution) {
            ImGui::TextColored(accent, "Directional   /   %u x %u", cascade.mapResolution, cascade.mapResolution);
            ImGui::Text("Selected casters  %zu     Draws  %u", cascade.casters.primitiveIndices.size(), frameDraws);
            ImGui::SetItemTooltip("Selected primitives in this view and shadow draws across the last frame after material filtering.");
            ImGui::Separator();
            drawControls();
            drawImage(window, view);
            drawProjection(cascade);
        } else {
            ImGui::TextDisabled("No active shadow cascade");
        }
    }
    ImGui::End();
}
