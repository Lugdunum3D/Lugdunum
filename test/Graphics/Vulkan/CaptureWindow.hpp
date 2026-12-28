#pragma once

#include <lug/Graphics/Vulkan/Vulkan.hpp>

#if defined(LUG_SYSTEM_WINDOWS)
#include <stdexcept>
#include <string>

namespace captureTest {

// Restrict the search to this test's thread, even if another instance is running.
inline HWND findWindow(const std::string& title) {
    struct Window {
        const std::string& title;
        HWND handle;

        static BOOL CALLBACK find(HWND handle, LPARAM user) {
            auto& window = *reinterpret_cast<Window*>(user);
            char text[128]{};
            if (GetWindowTextA(handle, text, sizeof(text)) && window.title == text) {
                window.handle = handle;
                return FALSE;
            }
            return TRUE;
        }
    };
    Window window{title, nullptr};
    EnumThreadWindows(GetCurrentThreadId(), Window::find, reinterpret_cast<LPARAM>(&window));
    if (!window.handle) throw std::runtime_error("Cannot find test window " + title);
    return window.handle;
}

inline void resizeWindow(const std::string& title, int width, int height) {
    const auto handle = findWindow(title);
    RECT client{}, outer{};
    if (!GetClientRect(handle, &client) || !GetWindowRect(handle, &outer) ||
        !SetWindowPos(handle, nullptr, 0, 0, width + outer.right - outer.left - client.right,
                      height + outer.bottom - outer.top - client.bottom, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE)) {
        throw std::runtime_error("Failed to resize " + title);
    }
}

} // namespace captureTest
#endif
