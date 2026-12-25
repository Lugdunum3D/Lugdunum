#include "BoundsOverlay.hpp"
#include "BoundsProjection.hpp"
#include <imgui.h>

namespace {
constexpr ImU32 keptColor = IM_COL32(66, 227, 139, 180);
constexpr ImU32 culledColor = IM_COL32(255, 85, 82, 205);
constexpr ImU32 frustumColor = IM_COL32(255, 211, 59, 255);
}

void BoundsOverlay::drawControls(const lug::Graphics::Render::View& view) {
    if (!ImGui::CollapsingHeader("Debug", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    ImGui::Checkbox("Show bounding boxes", &_enabled);
    if (view.isFrustumFrozen()) {
        ImGui::Checkbox("Show frozen frustum", &_showFrustum);
        ImGui::SameLine();
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(frustumColor), "Frozen");
    }
    if (!_enabled) {
        return;
    }

    ImGui::PushID("bounds");
    ImGui::PushItemWidth(158.0f);
    const char* modes[] = {"All primitives", "Single primitive"};
    ImGui::Combo("Display", &_mode, modes, IM_ARRAYSIZE(modes));
    if (_mode == 1 && _total > 0) {
        ImGui::SliderInt("Primitive", &_selected, 0, _total - 1, "%d", ImGuiSliderFlags_AlwaysClamp);
    }
    const char* coloring[] = {"Visibility", "Custom"};
    ImGui::Combo("Coloring", &_coloring, coloring, IM_ARRAYSIZE(coloring));
    if (_coloring == 0) {
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(keptColor), "Kept");
        ImGui::SameLine();
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(culledColor), "Culled");
    } else {
        ImGui::ColorEdit4("Color", _color, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar);
    }
    if (view.isFrustumFrozen()) {
        ImGui::Checkbox("Show culled only", &_culledOnly);
    } else {
        ImGui::TextDisabled("Freeze and move to see culled boxes");
    }
    ImGui::SliderFloat("Line width", &_width, 1.f, 4.f, "%.1f px", ImGuiSliderFlags_AlwaysClamp);
    ImGui::PopItemWidth();
    ImGui::Text("Boxes %d    Invalid %d", _total, _invalid);
    ImGui::TextDisabled("Drawn segments %d", _segments);
    ImGui::PopID();
}

void BoundsOverlay::draw(const lug::Graphics::Scene::Node& root, const lug::Graphics::Render::View& view) {
    const auto camera = view.getCamera();
    const auto& viewport = view.getViewport();
    const bool drawFrustum = view.isFrustumFrozen() && _showFrustum;
    if ((!_enabled && !drawFrustum) || !camera || !camera->getParent() ||
        viewport.extent.width <= 0 || viewport.extent.height <= 0) {
        return;
    }

    const auto viewProjection = camera->getProjectionMatrix() * camera->getViewMatrix();
    auto* list = ImGui::GetBackgroundDrawList();
    const auto frustum = view.getCullingFrustum();
    const bool culledOnly = _culledOnly && view.isFrustumFrozen();
    const ImU32 customColor = ImGui::ColorConvertFloat4ToU32({_color[0], _color[1], _color[2], _color[3]});
    const auto line = [list](ImU32 color, float width) {
        return [=](const lug::Math::Vec2f& a, const lug::Math::Vec2f& b) {
            list->AddLine({a.x(), a.y()}, {b.x(), b.y()}, color, width);
        };
    };

    _total = _invalid = _segments = 0;
    const auto visit = [&](const auto& self, const lug::Graphics::Scene::Node& node) -> void {
        if (const auto* instance = node.getMeshInstance()) {
            for (const auto& box : instance->worldBounds) {
                const int index = _total++;
                if (!box.isValid()) {
                    ++_invalid;
                } else if (_mode == 0 || index == _selected) {
                    const bool kept = frustum.intersects(box);
                    if (culledOnly && kept) {
                        continue;
                    }
                    const ImU32 color = _coloring == 0 ? (kept ? keptColor : culledColor) : customColor;
                    _segments += bounds::projectBox(box, viewProjection, viewport, line(color, _width));
                }
            }
        }
        for (const auto* child : node.getChildren()) {
            self(self, *static_cast<const lug::Graphics::Scene::Node*>(child));
        }
    };

    const auto& scissor = view.getScissor();
    list->PushClipRect({scissor.offset.x, scissor.offset.y},
                       {scissor.offset.x + scissor.extent.width, scissor.offset.y + scissor.extent.height}, true);
    if (_enabled) {
        visit(visit, root);
    }
    if (drawFrustum) {
        bounds::projectFrustum(view.getFrozenInverseViewProjection(), viewProjection, viewport,
                               line(frustumColor, 2.5f));
    }
    list->PopClipRect();
    if (_selected >= _total) {
        _selected = 0;
    }
}
