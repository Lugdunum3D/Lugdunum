#include "RenderStatsOverlay.hpp"

#include <algorithm>
#include <cstdio>
#include <numeric>
#include <string>
#include <imgui.h>

namespace {
const ImVec4 accent{0.29f, 0.86f, 0.76f, 1.0f};

void numberRight(uint64_t value) {
    auto number = std::to_string(value);
    for (auto i = number.size(); i > 3; i -= 3) {
        number.insert(i - 3, " ");
    }
    const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(right - ImGui::CalcTextSize(number.c_str()).x);
    ImGui::TextUnformatted(number.c_str());
}

void counter(const char* label, uint64_t value) {
    ImGui::TextUnformatted(label);
    ImGui::SameLine();
    numberRight(value);
}

void reduction(const char* label, uint64_t culled, uint64_t total) {
    const float ratio = total ? static_cast<float>(culled) / static_cast<float>(total) : 0.0f;
    char text[64];
    std::snprintf(text, sizeof(text), "%.1f%% %s culled", 100.0f * ratio, label);
    ImGui::ProgressBar(ratio, {-1.f, 0.f}, text);
}

void drawCulling(lug::Graphics::Render::View& view, const lug::Graphics::RenderStats::Culling& stats) {
    if (!ImGui::CollapsingHeader("Frustum culling", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    bool enabled = view.isFrustumCullingEnabled();
    if (ImGui::Checkbox("Enabled", &enabled)) {
        view.setFrustumCullingEnabled(enabled);
    }
    ImGui::SameLine(120.f);
    ImGui::BeginDisabled(!enabled);
    bool frozen = view.isFrustumFrozen();
    if (ImGui::Checkbox("Freeze frustum", &frozen)) {
        view.setFrustumFrozen(frozen);
    }
    ImGui::SetItemTooltip("Freeze geometry only. Lights and shadows follow the camera.");
    ImGui::EndDisabled();

    if (ImGui::BeginTable("##Visibility", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextColumn();
        ImGui::TableNextColumn();
        ImGui::TextDisabled("Primitives");
        ImGui::TableNextColumn();
        ImGui::TextDisabled("Triangles");
        const auto row = [](const char* name, uint32_t sets, uint64_t triangles) {
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(name);
            ImGui::TableNextColumn();
            numberRight(sets);
            ImGui::TableNextColumn();
            numberRight(triangles);
        };
        row("Candidates", stats.candidatePrimitiveSets, stats.candidateTriangles);
        row("Kept", stats.candidatePrimitiveSets - stats.culledPrimitiveSets,
            stats.candidateTriangles - stats.culledTriangles);
        row("Culled", stats.culledPrimitiveSets, stats.culledTriangles);
        ImGui::EndTable();
    }
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, {0.10f, 0.44f, 0.40f, 1.0f});
    reduction("primitives", stats.culledPrimitiveSets, stats.candidatePrimitiveSets);
    reduction("triangles", stats.culledTriangles, stats.candidateTriangles);
    ImGui::PopStyleColor();
    counter("Invalid bounds", stats.invalidBounds);
    if (ImGui::TreeNode("Lights")) {
        counter("Candidates", stats.candidateLights);
        counter("Kept", stats.candidateLights - stats.culledLights);
        counter("Culled", stats.culledLights);
        reduction("lights", stats.culledLights, stats.candidateLights);
        ImGui::TreePop();
    }
    ImGui::Text("CPU traversal + queue   %.3f ms", stats.queueBuildTimeMs);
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

void RenderStatsOverlay::draw(lug::Graphics::Render::View& view) const {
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
    const auto& gpu = frame.gpu;
    if (gpu.frameNumber && ImGui::CollapsingHeader("GPU timings", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextColored(accent, "View total    %7.3f ms", gpu.viewMs);
        ImGui::SetItemTooltip("Through tone mapping, before ImGui and presentation. Includes submission gaps. Timings can overlap.");
        ImGui::Text("Forward       %7.3f ms", gpu.forwardMs);
        ImGui::SetItemTooltip("Shadow maps and scene, including MSAA resolve.");
        const auto optionalPass = [](const char* name, uint32_t count, double ms) {
            if (count) {
                ImGui::Text("%-14s%7.3f ms", name, ms);
            } else {
                ImGui::TextDisabled("%-14s    off", name);
            }
        };
        optionalPass("Shadow map", gpu.shadowPasses, gpu.shadowMs);
        ImGui::Text("Scene         %7.3f ms", gpu.sceneMs);
        ImGui::SetItemTooltip("Geometry, skybox and MSAA resolve.");
        ImGui::Text("  Geometry    %7.3f ms", gpu.geometryMs);
        optionalPass("  MSAA resolve", gpu.resolvePasses, gpu.resolveMs);
        if (gpu.upscalePasses) optionalPass("  Temporal upscale", gpu.upscalePasses, gpu.upscaleMs);
        optionalPass("Bloom", gpu.bloomPasses, gpu.bloomMs);
        ImGui::SetItemTooltip("From Forward completion to tone mapping, including glow copy, blur and blend.");
        ImGui::Text("Tone mapping  %7.3f ms", gpu.toneMappingMs);
        ImGui::TextDisabled("GPU frame %llu   |   %u view%s", static_cast<unsigned long long>(gpu.frameNumber),
                            gpu.viewCount, gpu.viewCount == 1 ? "" : "s");
    }
    if (ImGui::CollapsingHeader("Rendering", ImGuiTreeNodeFlags_DefaultOpen)) {
        counter("Scene triangles", frame.triangles);
        counter("Draw calls", frame.drawCalls);
        ImGui::Indent();
        counter("Scene", frame.sceneDrawCalls);
        if (frame.shadowDrawCalls) {
            counter("Shadows", frame.shadowDrawCalls);
        }
        counter("Skybox", frame.skyBoxDrawCalls);
        counter("Post-processing", frame.postProcessDrawCalls);
        counter("ImGui", frame.guiDrawCalls);
        ImGui::Unindent();
        if (frame.shadowLayers) {
            counter("Shadow layers", frame.shadowLayers);
        }
    }

    drawCulling(view, frame.culling);

    if (ImGui::CollapsingHeader("Descriptor sets")) {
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
