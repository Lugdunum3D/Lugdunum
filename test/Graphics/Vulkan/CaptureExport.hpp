#pragma once

#include "../PbrColorReference.hpp"

#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <lug/Graphics/Vulkan/Render/ToneMappingCapture.hpp>
#include <lug/Graphics/Vulkan/Vulkan.hpp>

namespace captureTest {

inline void writeBytes(const std::string& path, const std::vector<uint8_t>& bytes) {
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.close();
    if (!stream) {
        throw std::runtime_error("Cannot export " + path);
    }
}

// Width and height remain aliases for the full output in the native inspector.
inline void writeLayout(std::ostream& json, const lug::Graphics::Vulkan::Render::ToneMappingCapture::Frame& frame,
                        const VkPhysicalDeviceProperties& gpu) {
    const auto& src = frame.before;
    const auto& dst = frame.after;
    const auto& area = frame.displayArea;
    const bool native = src.width == area.extent.width && src.height == area.extent.height;
    json << "  \"version\": 2, \"frame\": " << frame.frameNumber << ",\n"
         << "  \"width\": " << dst.width << ", \"height\": " << dst.height << ", \"origin\": \"top-left\", \"packed\": true,\n"
         << "  \"renderExtent\": {\"width\": " << src.width << ", \"height\": " << src.height << "},\n"
         << "  \"displayExtent\": {\"width\": " << dst.width << ", \"height\": " << dst.height << "},\n"
         << "  \"displayArea\": {\"x\": " << area.offset.x << ", \"y\": " << area.offset.y
         << ", \"width\": " << area.extent.width << ", \"height\": " << area.extent.height << "},\n"
         << "  \"upscaling\": \"" << (native ? "native" : "bilinear") << "\", \"subTexelPrecisionBits\": "
         << gpu.limits.subTexelPrecisionBits << ",\n";
}

inline void writePlaneSize(std::ostream& json, uint32_t width, uint32_t height, size_t bytes) {
    json << ", \"width\": " << width << ", \"height\": " << height << ", \"bytes\": " << bytes;
}

inline void writeDeviceAndCurve(std::ostream& json, const VkPhysicalDeviceProperties& gpu) {
    json << "  \"gpu\": {\"vendorId\": " << gpu.vendorID << ", \"deviceId\": " << gpu.deviceID
         << ", \"driverVersion\": " << gpu.driverVersion << "},\n"
         << "  \"toneMapping\": {\"curve\": \"Uncharted2\", \"gain\": " << pbr::toneMappingGain
         << ", \"white\": " << pbr::whitePoint << ", \"gamma\": " << pbr::outputGamma << ", \"ev\": 0},\n";
}

} // namespace captureTest
