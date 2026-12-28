#pragma once

#include <string>

namespace materials {
void runLightingStress(bool msaa, const std::string& exportDirectory);
#if defined(_WIN32)
enum class WindowTest { Resize, Minimize, MinimizePaused };
void runWindowStress(bool msaa, WindowTest test, const std::string& exportDirectory);
#endif
} // namespace materials
