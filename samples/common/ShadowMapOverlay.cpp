#include "ShadowMapOverlay.hpp"

#include <algorithm>
#include <cmath>
#include <string>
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
    if (!ImGui::CollapsingHeader("Shadow bias")) {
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

void drawLayerSelector(ShadowMapViewport& viewport, uint32_t count) {
    const ImVec4 colors[] = {{0.25f, 0.94f, 0.46f, 1.f}, {0.38f, 0.68f, 1.f, 1.f},
                             {1.f, 0.65f, 0.24f, 1.f}, {0.83f, 0.50f, 1.f, 1.f}};
    static_assert(IM_ARRAYSIZE(colors) == lug::Graphics::Render::MaxShadowCascades, "Missing cascade color");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Layer");
    ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, {0.5f, 0.5f});
    for (uint32_t i = 0; i < count; ++i) {
        ImGui::SameLine(i ? 0.f : 70.f);
        ImGui::PushStyleColor(ImGuiCol_Text, colors[i]);
        if (ImGui::Selectable(std::to_string(i + 1).c_str(), i == viewport.layer(), 0, {36.f, ImGui::GetFrameHeight()})) {
            viewport.selectLayer(i, count);
        }
        ImGui::PopStyleColor();
    }
    ImGui::PopStyleVar();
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

void ShadowMapOverlay::drawSettings(lug::Graphics::Render::Light& sun, lug::Graphics::Render::View& view) {
    using lug::Graphics::Render::MaxShadowCascades;
    using lug::Graphics::Render::ShadowDebugMode;
    int mode = static_cast<int>(view.getShadowDebugMode());
    const char* modes[] = {"Normal", "Cascades", "Transitions"};
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Scene");
    ImGui::SameLine(70.f);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (ImGui::Combo("##ShadowDebug", &mode, modes, IM_ARRAYSIZE(modes))) {
        view.setShadowDebugMode(static_cast<ShadowDebugMode>(mode));
    }
    ImGui::SetItemTooltip("Tint the scene by cascade or highlight only the blended regions.");

    if (!ImGui::CollapsingHeader("Cascade settings")) {
        return;
    }
    auto settings = sun.getDirectionalShadowSettings();
    // Stage allocation changes only. Other controls always edit the live settings.
    if (!_pendingCount) {
        _pendingCount = settings.cascadeCount;
        _pendingResolution = settings.resolution;
    }
    ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x - 102.f);
    ImGui::SliderInt("Cascades", &_pendingCount, 1, MaxShadowCascades, "%d", ImGuiSliderFlags_AlwaysClamp);
    const uint32_t sizes[] = {512, 1024, 1536, 2048, 4096};
    const auto resolution = std::to_string(_pendingResolution);
    if (ImGui::BeginCombo("Resolution", resolution.c_str())) {
        for (auto size : sizes) {
            if (ImGui::Selectable(std::to_string(size).c_str(), size == _pendingResolution)) {
                _pendingResolution = size;
            }
        }
        ImGui::EndCombo();
    }
    const bool pending = _pendingCount != settings.cascadeCount || _pendingResolution != settings.resolution;
    ImGui::BeginDisabled(!pending);
    const bool apply = ImGui::Button("Apply");
    ImGui::SameLine();
    const bool cancel = ImGui::Button("Cancel");
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("Count & size only");
    ImGui::Separator();

    if (apply) {
        settings.cascadeCount = static_cast<uint8_t>(_pendingCount);
        settings.resolution = _pendingResolution;
    }
    if (apply || cancel || !pending) {
        _pendingCount = 0;
    }
    bool changed = ImGui::SliderFloat("Max distance", &settings.maxDistance, 1.f, 100.f, "%.1f m", ImGuiSliderFlags_AlwaysClamp);
    changed |= ImGui::SliderFloat("Split lambda", &settings.splitLambda, 0.f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetItemTooltip("0 = uniform splits, 1 = logarithmic splits.");
    float percent = settings.transitionFraction * 100.f;
    if (ImGui::SliderFloat("Transition", &percent, 0.f, 100.f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) {
        settings.transitionFraction = percent / 100.f;
        changed = true;
    }
    ImGui::PopItemWidth();
    changed |= ImGui::Checkbox("Stabilization", &settings.stabilize);
    ImGui::SameLine();
    if (ImGui::Button("Reset defaults")) {
        settings = _defaults;
        view.setShadowDebugMode(ShadowDebugMode::Normal);
        _pendingCount = 0;
        changed = true;
    }
    ImGui::SetItemTooltip("Restore all sample shadow settings immediately, including map count and resolution.");
    if (apply || changed) {
        sun.setDirectionalShadowSettings(settings);
    }
}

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
        _viewport.setZoom(1);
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
        _display.layer = _viewport.layer();
        ImGui::GetWindowDrawList()->AddImage(window.getShadowMapTextureId(view, _display), lo, hi,
                                            {uv.x(), uv.y()}, {uv.x() + span, uv.y() + span});
    }
    if (hovered) {
        const auto texel = _viewport.texel((io.MousePos.x - lo.x + 0.5f) / side, (io.MousePos.y - lo.y + 0.5f) / side,
                                           view.getShadowCascades().layers[_viewport.layer()].mapResolution);
        ImGui::TextColored(accent, "Texel  %d, %d", texel.x(), texel.y());
    } else {
        ImGui::TextDisabled("Hover for texel");
    }
    ImGui::SameLine(165.f);
    ImGui::TextDisabled(_viewport.zoom() > 1 ? "Drag to pan" : "Zoom to pan");
}

void ShadowMapOverlay::draw(lug::Graphics::Vulkan::Render::Window& window, lug::Graphics::Render::View& view,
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
        if (sun) {
            drawSettings(*sun, view);
        }
        const auto count = cascades.layout.count;
        _viewport.selectLayer(_viewport.layer(), count);
        if (cascades.error != lug::Graphics::Render::DirectionalShadowCascades::Error::None) {
            ImGui::TextDisabled("Invalid shadow configuration");
        } else if (count && !frame.shadowLayers) {
            ImGui::TextDisabled("Shadow map unavailable");
        } else if (count) {
            drawLayerSelector(_viewport, count);
            const auto layer = _viewport.layer();
            const auto& cascade = cascades.layers[layer];
            const auto& split = cascades.layout.intervals[layer];
            ImGui::TextColored(accent, "%u x %u    Split %.2f - %.2f m", cascade.mapResolution, cascade.mapResolution,
                               split.nearDepth, split.farDepth);
            ImGui::SetItemTooltip("Logical interval in camera depth. Projection includes the incoming overlap.");
            if (split.blendStart < split.farDepth) {
                ImGui::Text("Blend from %.2f m", split.blendStart);
            } else {
                ImGui::TextDisabled("No outgoing blend");
            }
            ImGui::Text("Casters  %zu    Layer draws  %u", cascade.casters.primitiveIndices.size(),
                        frame.shadowMaps.layers[layer].drawCalls);
            ImGui::SetItemTooltip("Selected casters in this view. Draws for this layer across views after material filtering.");
            if (sun) {
                drawFilter(*sun, comparisonSupported);
                drawBias(*sun, cascade);
            }
            drawProjection(cascade, !sun);
            ImGui::Separator();
            drawControls();
            drawImage(window, view, maxHeight);
        } else {
            ImGui::TextDisabled("No active shadow cascade");
        }
    }
    ImGui::End();
    if (!_enabled && sun) {
        view.setShadowDebugMode(lug::Graphics::Render::ShadowDebugMode::Normal);
    }
}
