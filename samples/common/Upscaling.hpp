#pragma once

#include <string>
#include <lug/Graphics/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace samples {

// Preserve each sample's existing argument parser and benchmark presets.
inline bool parseUpscaling(int& argc, char** argv, lug::Graphics::Renderer::InitInfo& info) {
    using Renderer = lug::Graphics::Renderer;
    int selected = 0;
    bool conflict = false;
    for (int i = 1; i < argc; ++i) {
        const std::string option{argv[i]};
        if (option == "--fsr-quality" || option == "--bilinear") {
            if (selected) {
                LUG_LOG.error("Specify --bilinear or --fsr-quality only once");
                return false;
            }
            selected = i;
        }
        conflict |= option.find("--benchmark") == 0 || option == "--msaa4x" ||
                    option == "--alpha-to-coverage" || option == "--reference=pex";
    }
    if (!selected) return true;
    if (conflict) {
        LUG_LOG.error("Upscaling requires single-sample rendering, bloom off and no benchmark preset");
        return false;
    }
    info.antialiasing = Renderer::Antialiasing::NoAA;
    info.bloomEnabled = false;
    info.gpuProfiling = true;
    if (std::string(argv[selected]) == "--fsr-quality") {
        info.temporal = Renderer::TemporalMode::Quality;
    } else {
        info.renderScale = 2.0 / 3.0;
    }
    for (int i = selected; i < argc; ++i) argv[i] = argv[i + 1];
    --argc;
    return true;
}

} // samples
