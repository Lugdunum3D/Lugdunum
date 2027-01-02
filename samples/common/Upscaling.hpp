#pragma once

#include <string>
#include <lug/Graphics/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>
#include <lug/Window/Window.hpp>
#if defined(LUG_SYSTEM_WINDOWS)
#include <windows.h>
#endif

namespace samples {

// Keep the client area in physical pixels even on a scaled Windows desktop.
inline void setBorderlessResolution(lug::Window::Window::InitInfo& window, bool fullHD) {
#if defined(LUG_SYSTEM_WINDOWS)
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#endif
    window.style = lug::Window::Style::None;
    window.width = fullHD ? 1920 : 1280;
    window.height = fullHD ? 1080 : 720;
}

// Preserve each sample's existing argument parser and benchmark presets.
inline bool parseDisplayOptions(int& argc, char** argv, lug::Graphics::Renderer::InitInfo& info, bool& fullHD) {
    using Renderer = lug::Graphics::Renderer;
    int selected = 0;
    int resolution = 0;
    bool benchmark = false;
    bool conflict = false;
    for (int i = 1; i < argc; ++i) {
        const std::string option{argv[i]};
        if (option == "--fsr-quality" || option == "--bilinear") {
            if (selected) {
                LUG_LOG.error("Specify --bilinear or --fsr-quality only once");
                return false;
            }
            selected = i;
        } else if (option == "--1080p") {
            if (resolution) {
                LUG_LOG.error("Specify --1080p only once");
                return false;
            }
            resolution = i;
        }
        benchmark |= option.find("--benchmark") == 0;
        conflict |= option == "--msaa4x" || option == "--alpha-to-coverage" || option == "--reference=pex";
    }
    if (selected && (benchmark || conflict)) {
        LUG_LOG.error("Upscaling requires single-sample rendering, bloom off and no benchmark preset");
        return false;
    }
    // Benchmark presets validate --1080p themselves (only the lights preset supports it).
    fullHD = resolution && !benchmark;
    if (!selected && !fullHD) return true;
    if (selected) {
        info.antialiasing = Renderer::Antialiasing::NoAA;
        info.bloomEnabled = false;
        info.gpuProfiling = true;
        if (std::string(argv[selected]) == "--fsr-quality") {
            info.temporal = Renderer::TemporalMode::Quality;
        } else {
            info.renderScale = 2.0 / 3.0;
        }
    }
    int kept = 1;
    for (int i = 1; i < argc; ++i) {
        if (i != selected && i != resolution) argv[kept++] = argv[i];
    }
    argc = kept;
    argv[argc] = nullptr;
    return true;
}

} // samples
