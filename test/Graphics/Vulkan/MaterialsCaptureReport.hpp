#pragma once

#include "../BilinearReference.hpp"
#include "../PbrColorReference.hpp"
#include "CaptureExport.hpp"
#include "SceneSettings.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <stdexcept>
#include <string>
#include <vector>

#include <lug/Graphics/Vulkan/Render/ToneMappingCapture.hpp>

namespace materials {
namespace capture {

using Frame = lug::Graphics::Vulkan::Render::ToneMappingCapture::Frame;
using Pixels = lug::Graphics::Vulkan::Render::ImageReadback::Pixels;

struct Report {
    std::vector<uint8_t> reference;  // RGB8, top left first
    std::vector<uint8_t> difference; // maximum absolute RGB error, in UNORM8 codes
    size_t exact{0};
    size_t overTolerance{0};
    size_t doubleAddOverTolerance{0};
    size_t partial{0};
    size_t partialOverTolerance{0};
    uint64_t sumAbsoluteError{0};
    int maxError{-1};
    bool coverage{false};
    size_t outsideChannels{0};
    std::array<size_t, 256> errors{};
    uint32_t worstX{0}, worstY{0}, channel{0};
    int expected{0}, actual{0};
};

inline bool isUnorm8(VkFormat format) {
    return format == VK_FORMAT_R8G8B8A8_UNORM || format == VK_FORMAT_B8G8R8A8_UNORM;
}

inline Report analyze(const Frame& frame, uint32_t subTexelBits) {
    const auto& src = frame.before;
    const auto& bg = frame.background;
    const auto area = frame.displayArea;
    const auto dst = area.extent;
    if (!src.width || !src.height || src.width > dst.width || src.height > dst.height ||
        area.offset.x < 0 || area.offset.y < 0 ||
        uint64_t(area.offset.x) + dst.width > frame.after.width || uint64_t(area.offset.y) + dst.height > frame.after.height ||
        !isUnorm8(frame.after.format) || (!isUnorm8(src.format) && src.format != VK_FORMAT_R16G16B16A16_SFLOAT) ||
        (!bg.bytes.empty() && (bg.width != src.width || bg.height != src.height || bg.format != frame.after.format))) {
        throw std::runtime_error("Invalid tone mapping layout");
    }
    for (const auto* plane : {&src, &bg, &frame.after}) {
        const size_t stride = isUnorm8(plane->format) ? 4 : 8;
        if (plane->bytes.size() != size_t(plane->width) * plane->height * stride) {
            throw std::runtime_error("Inconsistent tone mapping capture planes");
        }
    }
    const size_t count = size_t(dst.width) * dst.height;
    using Color = std::array<float, 4>;
    std::vector<Color> linear(size_t(src.width) * src.height);
    for (uint32_t y = 0; y < src.height; ++y) {
        for (uint32_t x = 0; x < src.width; ++x) {
            auto& texel = linear[size_t(y) * src.width + x];
            if (!src.rgba(x, y, texel)) throw std::runtime_error("Cannot decode HDR input");
            for (size_t c = 0; c < 3; ++c) {
                if (!std::isfinite(texel[c]) || texel[c] < 0.f) throw std::runtime_error("Unexpected tone mapping input");
            }
        }
    }

    Report result;
    result.reference.resize(count * 3);
    result.difference.resize(count);
    // The MSAA edge and legacy additive diagnostics use the native Materials clear color.
    result.coverage = !bg.bytes.empty() && src.width == frame.after.width && src.height == frame.after.height;
    const auto clear = scene::clearColor();
    const double steps = std::ldexp(1., static_cast<int>(subTexelBits));
    for (uint32_t y = 0; y < dst.height; ++y) {
        const auto v = pbr::linearTaps(y, src.height, dst.height);
        const auto* top = linear.data() + size_t(v.first) * src.width;
        const auto* bottom = linear.data() + size_t(v.second) * src.width;
        for (uint32_t x = 0; x < dst.width; ++x) {
            const auto u = pbr::linearTaps(x, src.width, dst.width);
            const auto px = x + static_cast<uint32_t>(area.offset.x);
            const auto py = y + static_cast<uint32_t>(area.offset.y);
            const size_t index = size_t(y) * dst.width + x;
            Color output{}, background{};
            if (!frame.after.rgba(px, py, output) || (result.coverage && !bg.rgba(x, y, background))) {
                throw std::runtime_error("Cannot decode presentation pixel");
            }
            int error = 0, doubleAdd = 0;
            bool black = true, uncovered = true;
            for (uint8_t c = 0; c < 3; ++c) {
                // hdr.frag samples the resolved input (including any bloom) before the nonlinear curve.
                const auto sample = [&](double wx, double wy) {
                    const auto hdr = pbr::bilinear(top[u.first][c], top[u.second][c], bottom[u.first][c],
                                                   bottom[u.second][c], wx, wy);
                    return pbr::evaluateOutput(hdr, 0.);
                };
                const auto source = sample(u.weight, v.weight);
                const int cpu = source.sdr;
                const int gpu = pbr::quantizeUnorm8(output[c]);
                const int delta = std::abs(cpu - gpu);
                if (delta > 1) {
                    // Bound the ideal filter by adjacent representable weights. Bilinear extrema
                    // occur at the four corners and tone mapping is monotonic for this input.
                    const double fx = u.weight * steps, fy = v.weight * steps;
                    int lo = cpu, hi = cpu;
                    for (double wx : {std::floor(fx), std::ceil(fx)}) {
                        for (double wy : {std::floor(fy), std::ceil(fy)}) {
                            const int code = sample(wx / steps, wy / steps).sdr;
                            lo = std::min(lo, code);
                            hi = std::max(hi, code);
                        }
                    }
                    if (gpu < lo - 1 || gpu > hi + 1) ++result.outsideChannels;
                }
                result.reference[3 * index + c] = source.sdr;
                ++result.errors[delta];
                result.sumAbsoluteError += delta;
                error = std::max(error, delta);
                if (delta > result.maxError) {
                    result.maxError = delta;
                    result.worstX = px;
                    result.worstY = py;
                    result.channel = c;
                    result.expected = cpu;
                    result.actual = gpu;
                }
                if (result.coverage) {
                    const auto destination = pbr::quantizeUnorm8(background[c]);
                    doubleAdd = std::max(doubleAdd, std::abs(gpu - pbr::compositeUnorm8(source, destination / 255.)));
                    black = black && destination == 0;
                    uncovered = uncovered && destination == pbr::quantizeUnorm8(clear(c));
                }
            }
            const bool partial = !black && !uncovered;
            result.partial += partial;
            result.partialOverTolerance += partial && error > 1;
            result.exact += error == 0;
            result.overTolerance += error > 1;
            result.doubleAddOverTolerance += doubleAdd > 1;
            result.difference[index] = static_cast<uint8_t>(error);
        }
    }
    return result;
}

// The directory is supplied explicitly by the test runner. Only fixed labels
// and numbers enter JSON. A manifest is written after its five planes.
inline void exportFrame(const std::string& directory, const Frame& frame, const Report& result,
                        const std::string& subject, bool msaa, int azimuth, const VkPhysicalDeviceProperties& gpu,
                        const char* lighting = nullptr) {
    const std::string rig = lighting ? std::string{lighting} + "-" : "";
    if (frame.background.bytes.empty()) throw std::runtime_error("Export requires WithBackground");
    const auto area = frame.displayArea.extent;
    const bool inset = area.width != frame.after.width || area.height != frame.after.height;
    const std::string pose = inset ? "inset" : azimuth < 0 ? "home" : "orbit-" + std::to_string(azimuth);
    const auto suffix = result.coverage ? "" : "-" + std::to_string(frame.before.width) + "x" + std::to_string(frame.before.height);
    const auto name = rig + subject + (msaa ? "-4x-" : "-1x-") + (frame.bloomEnabled ? "bloom-" : "plain-") + pose + suffix;
    const auto prefix = directory + "/" + name;
    captureTest::writeBytes(prefix + ".before.raw", frame.before.bytes);
    captureTest::writeBytes(prefix + ".background.raw", frame.background.bytes);
    captureTest::writeBytes(prefix + ".after.raw", frame.after.bytes);
    captureTest::writeBytes(prefix + ".reference.rgb8", result.reference);
    captureTest::writeBytes(prefix + ".error.r8", result.difference);

    std::ofstream json(prefix + ".json");
    json.imbue(std::locale::classic());
    json << std::boolalpha << std::setprecision(10);
    const auto native = [&](const char* label, const Pixels& plane) {
        json << "    \"" << label << "\": {\"file\": \"" << name << "." << label
             << ".raw\", \"vkFormat\": " << static_cast<int>(plane.format);
        captureTest::writePlaneSize(json, plane.width, plane.height, plane.bytes.size());
        json << "},\n";
    };
    json << "{\n";
    captureTest::writeLayout(json, frame, gpu);
    json << "  \"scene\": \"" << subject << "\", \"pose\": \"" << pose << "\",\n"
         << "  \"azimuthDegrees\": " << std::max(azimuth, 0) << ", \"fovYDegrees\": " << scene::fovY
         << ", \"samples\": " << (msaa ? 4 : 1) << ", \"bloom\": " << frame.bloomEnabled << ",\n";
    if (lighting) {
        json << "  \"lighting\": \"" << lighting << "\",\n";
    }
    json << "  \"backgroundInScene\": true,\n";
    captureTest::writeDeviceAndCurve(json, gpu);
    json << "  \"planes\": {\n";
    native("before", frame.before);
    native("background", frame.background);
    native("after", frame.after);
    json << "    \"reference\": {\"file\": \"" << name << ".reference.rgb8\", \"channels\": \"RGB\"";
    captureTest::writePlaneSize(json, area.width, area.height, result.reference.size());
    json << "},\n    \"error\": {\"file\": \"" << name << ".error.r8\", \"channels\": \"maxAbsRGB\"";
    captureTest::writePlaneSize(json, area.width, area.height, result.difference.size());
    json << "}\n  },\n"
         << "  \"stats\": {\"exact\": " << result.exact << ", \"maxError\": " << result.maxError
         << ", \"overOne\": " << result.overTolerance << ", \"sumAbsoluteError\": " << result.sumAbsoluteError
         << ", \"outsideChannels\": " << result.outsideChannels;
    if (result.coverage) {
        json << ", \"overOneIfAdded\": " << result.doubleAddOverTolerance
             << ", \"partial\": " << result.partial << ", \"partialOverOne\": " << result.partialOverTolerance;
    }
    json << "}\n}\n";
    json.close();
    if (!json) {
        throw std::runtime_error("Cannot export " + prefix + ".json");
    }
}

} // capture
} // materials
