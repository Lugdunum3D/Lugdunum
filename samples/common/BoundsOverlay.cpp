#include "BoundsOverlay.hpp"
#include "BoundsProjection.hpp"
#include <imgui.h>

void BoundsOverlay::drawControls() {
    if (!ImGui::CollapsingHeader("Debug", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    ImGui::Checkbox("Show bounding boxes", &_enabled);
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
    ImGui::ColorEdit4("Color", _color, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar);
    ImGui::SliderFloat("Line width", &_width, 1.f, 4.f, "%.1f px", ImGuiSliderFlags_AlwaysClamp);
    ImGui::PopItemWidth();
    ImGui::Text("Boxes %d    Invalid %d", _total, _invalid);
    ImGui::TextDisabled("Drawn segments %d", _segments);
    ImGui::PopID();
}

void BoundsOverlay::draw(const lug::Graphics::Scene::Node& root, const lug::Graphics::Render::View& view) {
    const auto camera = view.getCamera();
    const auto& viewport = view.getViewport();
    if (!_enabled || !camera || viewport.extent.width <= 0 || viewport.extent.height <= 0) {
        return;
    }

    const auto viewProjection = camera->getProjectionMatrix() * camera->getViewMatrix();
    auto* list = ImGui::GetBackgroundDrawList();
    const ImU32 color = ImGui::ColorConvertFloat4ToU32({_color[0], _color[1], _color[2], _color[3]});
    const auto line = [&](const lug::Math::Vec2f& a, const lug::Math::Vec2f& b) {
        list->AddLine({a.x(), a.y()}, {b.x(), b.y()}, color, _width);
    };

    _total = _invalid = _segments = 0;
    const auto visit = [&](const auto& self, const lug::Graphics::Scene::Node& node) -> void {
        if (const auto* instance = node.getMeshInstance()) {
            for (const auto& box : instance->worldBounds) {
                const int index = _total++;
                if (!box.isValid()) {
                    ++_invalid;
                } else if (_mode == 0 || index == _selected) {
                    _segments += bounds::projectBox(box, viewProjection, viewport, line);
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
    visit(visit, root);
    list->PopClipRect();
    if (_selected >= _total) {
        _selected = 0;
    }
}
