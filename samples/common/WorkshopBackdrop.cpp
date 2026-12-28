// Generate a small, soft SDR panorama for the legacy skybox pass only.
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
    // Average radiance before display conversion. Overlapping tent filters
    // wrap in longitude. Linear sampling smooths the remaining 64 x 32 grid.
    constexpr int step = 32;
    std::ofstream file{argv[2], std::ios::binary};
    file << "P6\n" << w / step << ' ' << h / step << "\n255\n";
    for (int y = step / 2; y < h; y += step) {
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
            for (double value : sum) {
                const double linear = value / weight;
                const auto encoded = std::pow(linear / (1.0 + linear), 1.0 / 2.2);
                file.put(static_cast<char>(static_cast<unsigned char>(255.0 * encoded + 0.5)));
            }
        }
    }
    file.close();
    return file ? 0 : 1;
}
