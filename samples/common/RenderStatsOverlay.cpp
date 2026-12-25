#include "RenderStatsOverlay.hpp"

#include <algorithm>
#include <cstdio>
#include <numeric>
#include <string>
#include <imgui.h>

namespace {
const ImVec4 accent{0.29f, 0.86f, 0.76f, 1.0f};

void counter(const char* label, uint64_t value) {
    auto number = std::to_string(value);
    for (auto i = number.size(); i > 3; i -= 3) {
        number.insert(i - 3, " ");
    }
    const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    ImGui::TextUnformatted(label);
    ImGui::SameLine(right - ImGui::CalcTextSize(number.c_str()).x);
    ImGui::TextUnformatted(number.c_str());
}

void hitRate(uint64_t hits, uint64_t misses) {
    if (hits + misses == 0) {
        ImGui::TextDisabled("--");
        return;
    }
    const double percent = 100.0 * hits / (hits + misses);
    const ImVec4 color = percent >= 95.0 ? accent :
                         percent >= 80.0 ? ImVec4{1.0f, 0.74f, 0.31f, 1.0f} :
                                           ImVec4{1.0f, 0.43f, 0.39f, 1.0f};
    ImGui::TextColored(color, "%.1f%%", percent);
}
} // namespace

void RenderStatsOverlay::reset() {
    _latest = {};
    _cursor = 0;
    _count = 0;
}

void RenderStatsOverlay::record(const lug::Graphics::RenderStats& stats) {
    const auto& frame = stats.frame;
    if (frame.frameNumber == _latest.frame.frameNumber) {
        return;
    }
    _latest = stats;
    if (frame.frameTimeMs <= 0.0f) {
        return;
    }
    _times[_cursor] = frame.frameTimeMs;
    _cache[_cursor] = {frame.descriptorCacheHits, frame.descriptorCacheMisses};
    _cursor = (_cursor + 1) % historySize;
    if (_count < historySize) {
        ++_count;
    }
}

void RenderStatsOverlay::draw() const {
    if (ImGui::CollapsingHeader("Performance", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (_count == 0) {
            ImGui::TextDisabled("Waiting for a frame...");
        } else {
            const auto end = _times.begin() + _count;
            const float mean = std::accumulate(_times.begin(), end, 0.0f) / _count;
            const float peak = *std::max_element(_times.begin(), end);
            ImGui::PushFont(nullptr, 18.0f);
            ImGui::TextColored(accent, "%.1f FPS", 1000.0f / mean);
            ImGui::PopFont();
            ImGui::SameLine(136.0f);
            ImGui::Text("%.2f ms / frame", mean);
            ImGui::PushStyleColor(ImGuiCol_PlotLines, accent);
            ImGui::PlotLines("##FrameTimes", _times.data(), _count, _cursor % _count, nullptr,
                             0.0f, std::max(20.0f, peak * 1.1f), {-1.0f, 52.0f});
            ImGui::PopStyleColor();
            ImGui::TextDisabled("Last %d frames    Peak %.2f ms", _count, peak);
        }
    }

    const auto& frame = _latest.frame;
    if (ImGui::CollapsingHeader("Rendering", ImGuiTreeNodeFlags_DefaultOpen)) {
        counter("Scene triangles", frame.triangles);
        counter("Draw calls", frame.drawCalls);
        ImGui::Indent();
        counter("Scene", frame.sceneDrawCalls);
        counter("Skybox", frame.skyBoxDrawCalls);
        counter("Post-processing", frame.postProcessDrawCalls);
        counter("ImGui", frame.guiDrawCalls);
        ImGui::Unindent();
    }

    if (ImGui::CollapsingHeader("Descriptor sets", ImGuiTreeNodeFlags_DefaultOpen)) {
        const auto& resources = _latest.resources;
        counter("Pools", resources.descriptorPools);
        const float usage = resources.descriptorSetCapacity ?
            static_cast<float>(resources.descriptorSets) / resources.descriptorSetCapacity : 0.0f;
        char label[64];
        std::snprintf(label, sizeof(label), "%u / %u allocated  (%.1f%%)",
                      resources.descriptorSets, resources.descriptorSetCapacity, 100.0f * usage);
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, {0.10f, 0.44f, 0.40f, 1.0f});
        ImGui::ProgressBar(usage, {-1.0f, 0.0f}, label);
        ImGui::PopStyleColor();

        ImGui::Text("Hits %u    Misses %u", frame.descriptorCacheHits, frame.descriptorCacheMisses);
        // Weight by lookups so a quiet frame cannot dominate the hit rate.
        uint64_t hits = 0;
        uint64_t misses = 0;
        for (int i = 0; i < _count; ++i) {
            hits += _cache[i].hits;
            misses += _cache[i].misses;
        }
        ImGui::TextDisabled("Now");
        ImGui::SameLine();
        hitRate(frame.descriptorCacheHits, frame.descriptorCacheMisses);
        ImGui::SameLine(136.0f);
        ImGui::TextDisabled("%d frames", _count);
        ImGui::SameLine();
        hitRate(hits, misses);
    }
}
