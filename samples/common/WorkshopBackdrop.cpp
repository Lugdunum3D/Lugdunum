// Filter the visible sky in linear HDR. Only the renderer applies the display curve.
// The lighting probes always sample the unmodified, full resolution HDR file.
#define STBI_ONLY_HDR
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <memory>

int main(int argc, char** argv) {
    if (argc != 3) {
        return 1;
    }
    int w, h, channels;
    std::unique_ptr<float, decltype(&stbi_image_free)> hdr{
        stbi_loadf(argv[1], &w, &h, &channels, 3), stbi_image_free};
    if (!hdr || w != 2048 || h != 1024) {
        return 1;
    }
    // Overlapping tent filters wrap in longitude.
    constexpr int step = 32;
    constexpr int width = 2048 / step;
    std::ofstream file{argv[2], std::ios::binary};
    file << "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y " << h / step << " +X " << width << '\n';
    for (int y = step / 2; y < h; y += step) {
        unsigned char rowRGBE[4][width]{};
        for (int x = step / 2; x < w; x += step) {
            double sum[3]{};
            double weight = 0;
            for (int j = -step; j <= step; ++j) {
                const int row = std::max(0, std::min(h - 1, y + j));
                for (int i = -step; i <= step; ++i) {
                    const double tap = (step - std::abs(i)) * (step - std::abs(j));
                    const int index = 3 * (row * w + (x + i + w) % w);
                    for (int c = 0; c < 3; ++c) {
                        sum[c] += hdr.get()[index + c] * tap;
                    }
                    weight += tap;
                }
            }
            // Radiance RGBE stores a shared base-two exponent. Black is four zero bytes.
            const double peak = std::max({sum[0], sum[1], sum[2]}) / weight;
            if (peak < 1e-32) continue;
            int exponent;
            std::frexp(peak, &exponent);
            const double scale = std::ldexp(256., -exponent) / weight;
            for (int c = 0; c < 3; ++c) {
                rowRGBE[c][x / step] = static_cast<unsigned char>(sum[c] * scale);
            }
            rowRGBE[3][x / step] = static_cast<unsigned char>(exponent + 128);
        }
        // One literal run per channel of this fixed 64-pixel scanline.
        file.put(2).put(2).put(0).put(width);
        for (const auto& channel : rowRGBE) {
            file.put(width).write(reinterpret_cast<const char*>(channel), width);
        }
    }
    file.close();
    return file ? 0 : 1;
}
