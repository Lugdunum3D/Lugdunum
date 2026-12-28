#pragma once

#include "../PbrColorReference.hpp"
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
    size_t withoutBackgroundOverTolerance{0};
    size_t partial{0};
    size_t partialOverTolerance{0};
    uint64_t sumAbsoluteError{0};
    int maxError{0};
};

inline bool isUnorm8(VkFormat format) {
    return format == VK_FORMAT_R8G8B8A8_UNORM || format == VK_FORMAT_B8G8R8A8_UNORM;
}

inline Report analyze(const Frame& frame) {
    const auto width = frame.after.width;
    const auto height = frame.after.height;
    if (!width || !height || !isUnorm8(frame.after.format) || frame.background.format != frame.after.format ||
        (!isUnorm8(frame.before.format) && frame.before.format != VK_FORMAT_R16G16B16A16_SFLOAT)) {
        throw std::runtime_error("Unsupported tone mapping capture formats or extent");
    }
    const size_t count = static_cast<size_t>(width) * height;
    for (const auto* plane : {&frame.before, &frame.background, &frame.after}) {
        const size_t stride = isUnorm8(plane->format) ? 4 : 8;
        if (plane->width != width || plane->height != height || plane->bytes.size() != count * stride) {
            throw std::runtime_error("Inconsistent tone mapping capture planes");
        }
    }

    // Reuse the exact double-precision model for the 256 possible input codes.
    // Floating-point input must bypass this table to preserve values above one.
    std::array<pbr::Channel, 256> table{};
    for (size_t i = 0; i < table.size(); ++i) {
        table[i] = pbr::evaluateOutput(static_cast<double>(i) / 255., 0.);
    }

    Report result;
    result.reference.resize(count * 3);
    result.difference.resize(count);
    const auto clear = scene::clearColor();
    const std::array<uint8_t, 3> clearCodes{{
        pbr::quantizeUnorm8(clear.r()), pbr::quantizeUnorm8(clear.g()), pbr::quantizeUnorm8(clear.b())
    }};
    for (uint32_t y = 0; y < height; ++y) {
        for (uint32_t x = 0; x < width; ++x) {
            const size_t index = static_cast<size_t>(y) * width + x;
            std::array<float, 4> input{}, background{}, output{};
            if (!frame.before.rgba(x, y, input) || !frame.background.rgba(x, y, background) ||
                !frame.after.rgba(x, y, output)) {
                throw std::runtime_error("Cannot decode capture pixel");
            }
            int error = 0;
            int withoutBackground = 0;
            bool black = true;
            bool uncovered = true;
            for (size_t i = 0; i < 3; ++i) {
                if (!std::isfinite(input[i]) || input[i] < 0.f) {
                    throw std::runtime_error("Unexpected tone mapping input");
                }
                const auto source = isUnorm8(frame.before.format) ? table[pbr::quantizeUnorm8(input[i])]
                                                                  : pbr::evaluateOutput(input[i], 0.);
                const auto destination = pbr::quantizeUnorm8(background[i]);
                const auto expected = pbr::compositeUnorm8(source, destination / 255.);
                const auto actual = pbr::quantizeUnorm8(output[i]);
                const int delta = std::abs(actual - expected);
                result.reference[3 * index + i] = expected;
                result.sumAbsoluteError += delta;
                error = std::max(error, delta);
                withoutBackground = std::max(withoutBackground, std::abs(actual - source.sdr));
                black = black && destination == 0;
                uncovered = uncovered && destination == clearCodes[i];
            }
            // In Materials, covered samples write black to this attachment.
            // Intermediate resolved colors identify MSAA edges for diagnostics.
            const bool partial = !black && !uncovered;
            result.partial += partial;
            result.partialOverTolerance += partial && error > 1;
            result.exact += error == 0;
            result.overTolerance += error > 1;
            result.withoutBackgroundOverTolerance += withoutBackground > 1;
            result.maxError = std::max(result.maxError, error);
            result.difference[index] = static_cast<uint8_t>(error);
        }
    }
    return result;
}

inline void writeBytes(const std::string& path, const std::vector<uint8_t>& bytes) {
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.close();
    if (!stream) {
        throw std::runtime_error("Cannot export " + path);
    }
}

// The directory is supplied explicitly by the test runner. Only fixed labels
// and numbers enter JSON. A manifest is written after its five planes.
inline void exportFrame(const std::string& directory, const Frame& frame, const Report& result,
                        bool textured, bool msaa, int azimuth, const VkPhysicalDeviceProperties& gpu) {
    const std::string subject = textured ? "iron" : "grid";
    const std::string pose = azimuth < 0 ? "home" : "orbit-" + std::to_string(azimuth);
    const auto name = subject + (msaa ? "-4x-" : "-1x-") + (frame.bloomEnabled ? "bloom-" : "plain-") + pose;
    const auto prefix = directory + "/" + name;
    writeBytes(prefix + ".before.raw", frame.before.bytes);
    writeBytes(prefix + ".background.raw", frame.background.bytes);
    writeBytes(prefix + ".after.raw", frame.after.bytes);
    writeBytes(prefix + ".reference.rgb8", result.reference);
    writeBytes(prefix + ".error.r8", result.difference);

    std::ofstream json(prefix + ".json");
    json.imbue(std::locale::classic());
    json << std::boolalpha << std::setprecision(10);
    const auto native = [&](const char* label, const Pixels& plane) {
        json << "    \"" << label << "\": {\"file\": \"" << name << "." << label
             << ".raw\", \"vkFormat\": " << static_cast<int>(plane.format)
             << ", \"bytes\": " << plane.bytes.size() << "},\n";
    };
    json << "{\n  \"version\": 1, \"frame\": " << frame.frameNumber
         << ", \"scene\": \"" << subject << "\", \"pose\": \"" << pose << "\",\n"
         << "  \"width\": " << frame.after.width << ", \"height\": " << frame.after.height
         << ", \"origin\": \"top-left\", \"packed\": true,\n"
         << "  \"azimuthDegrees\": " << std::max(azimuth, 0) << ", \"fovYDegrees\": " << scene::fovY
         << ", \"samples\": " << (msaa ? 4 : 1) << ", \"bloom\": " << frame.bloomEnabled << ",\n"
         << "  \"gpu\": {\"vendorId\": " << gpu.vendorID << ", \"deviceId\": " << gpu.deviceID
         << ", \"driverVersion\": " << gpu.driverVersion << "},\n"
         << "  \"toneMapping\": {\"curve\": \"Uncharted2\", \"gain\": " << pbr::toneMappingGain
         << ", \"white\": " << pbr::whitePoint << ", \"gamma\": " << pbr::outputGamma << ", \"ev\": 0},\n"
         << "  \"planes\": {\n";
    native("before", frame.before);
    native("background", frame.background);
    native("after", frame.after);
    json << "    \"reference\": {\"file\": \"" << name << ".reference.rgb8\", \"channels\": \"RGB\"},\n"
         << "    \"error\": {\"file\": \"" << name << ".error.r8\", \"channels\": \"maxAbsRGB\"}\n  },\n"
         << "  \"stats\": {\"exact\": " << result.exact << ", \"maxError\": " << result.maxError
         << ", \"overOne\": " << result.overTolerance << ", \"sumAbsoluteError\": " << result.sumAbsoluteError
         << ", \"overOneWithoutBackground\": " << result.withoutBackgroundOverTolerance
         << ", \"partial\": " << result.partial << ", \"partialOverOne\": " << result.partialOverTolerance << "}\n}\n";
    json.close();
    if (!json) {
        throw std::runtime_error("Cannot export " + prefix + ".json");
    }
}

} // capture
} // materials
