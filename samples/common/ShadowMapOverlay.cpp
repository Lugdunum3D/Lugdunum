#include "ShadowMapOverlay.hpp"

#include <algorithm>
#include <cmath>
#include <imgui.h>
#include <lug/Graphics/Vulkan/Render/Window.hpp>

namespace {
using Mode = lug::Graphics::Vulkan::Gui::DepthDisplay::Mode;
const ImVec4 accent{0.29f, 0.86f, 0.76f, 1.f};

void drawFilter(lug::Graphics::Render::Light& sun, bool comparisonSupported) {
    using Filter = lug::Graphics::Render::ShadowFilter;
    const char* filters[] = {"Hard", "PCF 2x2", "PCF 3x3"};
    auto settings = sun.getDirectionalShadowSettings();
    int selected = static_cast<int>(comparisonSupported ? settings.filter : Filter::Hard);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Filter");
    ImGui::SameLine(70.f);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    ImGui::BeginDisabled(!comparisonSupported);
    if (ImGui::Combo("##ShadowFilter", &selected, filters, IM_ARRAYSIZE(filters))) {
        settings.filter = static_cast<Filter>(selected);
        sun.setDirectionalShadowSettings(settings);
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s", comparisonSupported ? "Filter sun visibility. The preview always shows unfiltered depth."
                                                   : "Bilinear depth comparison unavailable. Using hard shadows.");
    }
}

void drawBias(lug::Graphics::Render::Light& sun, const lug::Graphics::Render::ShadowCascade& cascade) {
    if (!ImGui::CollapsingHeader("Shadow bias", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }

    auto settings = sun.getDirectionalShadowSettings();
    bool disabled = !settings.biasEnabled;
    bool changed = ImGui::Checkbox("Disable bias", &disabled);
    settings.biasEnabled = !disabled;
    ImGui::SetItemTooltip("Bypass both offsets while keeping their values.");
    ImGui::SameLine();
    if (ImGui::Button("Reset bias")) {
        const lug::Graphics::Render::DirectionalShadowSettings defaults;
        settings.depthBias = defaults.depthBias;
        settings.slopeBias = defaults.slopeBias;
        settings.biasEnabled = defaults.biasEnabled;
        changed = true;
    }

    ImGui::BeginDisabled(!settings.biasEnabled);
    ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x - 86.f);
    changed |= ImGui::SliderFloat("Depth bias", &settings.depthBias, 0.f, 4.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetItemTooltip("Receiver offset in shadow texels. Too much can detach shadows at contact points.");
    changed |= ImGui::SliderFloat("Slope bias", &settings.slopeBias, 0.f, 4.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetItemTooltip("Scale the caster depth offset on surfaces at grazing angles to the sun.");
    ImGui::PopItemWidth();
    ImGui::EndDisabled();
    if (changed) {
        sun.setDirectionalShadowSettings(settings);
    }

    // Display the same normalized value that was sent to the shader for the last frame.
    ImGui::Text("Normalized depth bias   %.7f", cascade.getNormalizedDepthBias());
}

void drawProjection(const lug::Graphics::Render::ShadowCascade& cascade, bool expanded) {
    if (!ImGui::CollapsingHeader("Projection", expanded ? ImGuiTreeNodeFlags_DefaultOpen : ImGuiTreeNodeFlags_None)) {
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

void ShadowMapOverlay::drawImage(lug::Graphics::Vulkan::Render::Window& window, const lug::Graphics::Render::View& view,
                                 float maxHeight) {
    // Use the window limit, not last frame's auto-fit size. A scrollbar changes the
    // available width and must never decide whether the square fits vertically.
    const float width = ImGui::GetContentRegionAvail().x;
    const float footer = ImGui::GetTextLineHeightWithSpacing() + ImGui::GetStyle().WindowPadding.y;
    const float height = std::floor(maxHeight - ImGui::GetCursorPosY() - footer);
    // Keep a usable preview and allow scrolling on very short windows.
    const float side = std::max(1.f, std::min(width, std::max(128.f, height)));
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::floor((width - side) * 0.5f));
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
                                           view.getShadowCascades().layers.front().mapResolution);
        ImGui::TextColored(accent, "Texel  %d, %d", texel.x(), texel.y());
    } else {
        ImGui::TextDisabled("Hover for texel");
    }
    ImGui::SameLine(165.f);
    ImGui::TextDisabled(_viewport.zoom() > 1 ? "Drag to pan" : "Zoom to pan");
}

void ShadowMapOverlay::draw(lug::Graphics::Vulkan::Render::Window& window, const lug::Graphics::Render::View& view,
                            const lug::Graphics::RenderStats::Frame& frame, lug::Graphics::Render::Light* sun,
                            bool comparisonSupported) {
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
    const float maxHeight = std::max(80.f, size.y - 24.f);
    ImGui::SetNextWindowSizeConstraints({width, 0.f}, {width, maxHeight});
    ImGui::SetNextWindowBgAlpha(0.94f);
    if (ImGui::Begin("Shadow Map Inspector", &_enabled, ImGuiWindowFlags_AlwaysAutoResize)) {
        const auto& cascades = view.getShadowCascades();
        const auto& cascade = cascades.layers.front();
        if (cascades.error != lug::Graphics::Render::DirectionalShadowCascades::Error::None) {
            ImGui::TextDisabled("Invalid shadow configuration");
        } else if (cascades.layout.count && !frame.shadowLayers) {
            ImGui::TextDisabled("Shadow map unavailable");
        } else if (cascades.layout.count) {
            const bool singleMap = cascades.layout.count == 1;
            ImGui::TextColored(accent, "Directional  %u x %u", cascade.mapResolution, cascade.mapResolution);
            if (!singleMap) {
                ImGui::Text("Layer 1 / %u    Depth only", static_cast<unsigned>(cascades.layout.count));
            }
            ImGui::Text("Casters  %zu     Total draws  %u", cascade.casters.primitiveIndices.size(), frame.shadowDrawCalls);
            ImGui::SetItemTooltip("Selected primitives in the displayed layer and shadow draws across the last frame after material filtering.");
            if (sun && singleMap) {
                drawFilter(*sun, comparisonSupported);
                drawBias(*sun, cascade);
            }
            drawProjection(cascade, !sun || !singleMap);
            ImGui::Separator();
            drawControls();
            drawImage(window, view, maxHeight);
        } else {
            ImGui::TextDisabled("No active shadow cascade");
        }
    }
    ImGui::End();
}
