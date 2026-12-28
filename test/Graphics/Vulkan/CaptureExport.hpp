#pragma once

#include "../PbrColorReference.hpp"

#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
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

inline void writeDeviceAndCurve(std::ostream& json, const VkPhysicalDeviceProperties& gpu) {
    json << "  \"gpu\": {\"vendorId\": " << gpu.vendorID << ", \"deviceId\": " << gpu.deviceID
         << ", \"driverVersion\": " << gpu.driverVersion << "},\n"
         << "  \"toneMapping\": {\"curve\": \"Uncharted2\", \"gain\": " << pbr::toneMappingGain
         << ", \"white\": " << pbr::whitePoint << ", \"gamma\": " << pbr::outputGamma << ", \"ev\": 0},\n";
}

} // namespace captureTest
