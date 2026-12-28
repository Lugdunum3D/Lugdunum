#include "Application.hpp"

#include <chrono>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <imgui.h>
#include <lug/Graphics/Scene/Node.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

namespace {
using Clock = std::chrono::steady_clock;
constexpr unsigned cycles = 20;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

// Win32 dispatches the timer on the application thread during pollEvent().
// No worker reads renderer state, and only Application::run decides when to draw.
class Trial {
public:
    Trial(Application& app, HWND hwnd, bool msaa) : _app{app}, _window{*app.getWindow()}, _hwnd{hwnd}, _msaa{msaa} {}

    void run() {
        ImGui::GetIO().IniFilename = nullptr;
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouse;
        // A non-default pose reveals unwanted camera resets on restoration.
        const auto camera = _window.getRenderViews().front()->getCamera();
        camera->getParent()->translate({0.2f, 0.f, 0.f});
        _pose = camera->getViewMatrix();
        schedule(400);
        const bool ok = _app.run();
        KillTimer(_hwnd, timerId());
        if (_failure) std::rethrow_exception(_failure);
        check(ok && _closing && _restored == cycles, "incomplete minimization sequence");
        check(_window.isMinimized() && frame().frameNumber == _last, "rendered on close while minimized");
        std::cout << "PASS " << _restored << " restores and close while minimized" << std::endl;
    }

private:
    UINT_PTR timerId() { return reinterpret_cast<UINT_PTR>(this); }

    void schedule(UINT delay) {
        check(SetTimer(_hwnd, timerId(), delay, tick) != 0, "cannot schedule window test");
    }

    static void CALLBACK tick(HWND hwnd, UINT, UINT_PTR id, DWORD) {
        KillTimer(hwnd, id);
        auto& self = *reinterpret_cast<Trial*>(id);
        try {
            self.step();
        } catch (...) {
            // Do not unwind through DispatchMessage.
            self._failure = std::current_exception();
            self._app.close();
        }
    }

    const lug::Graphics::RenderStats::Frame& frame() const {
        return _app.getGraphics().getRenderer()->getRenderStats().frame;
    }

    void step() {
        if (_hidden) {
            check(IsIconic(_hwnd) && _window.isMinimized(), "minimization not reported");
            // Capture tools also drive the renderer directly, outside Application::run.
            check(_app.getGraphics().getRenderer()->beginFrame({}) == lug::Graphics::FrameStatus::Deferred,
                  "renderer accepted a minimized window");
            check(frame().frameNumber == _last && ImGui::GetTime() == _guiTime, "rendered while minimized");
            if (_restored == cycles) {
                _closing = true;
                check(PostMessageW(_hwnd, WM_CLOSE, 0, 0) != FALSE, "cannot request close");
                return;
            }
            _start = Clock::now();
            ShowWindow(_hwnd, SW_SHOWNOACTIVATE);
            _hidden = false;
            schedule(80);
            return;
        }

        check(!IsIconic(_hwnd) && !_window.isMinimized(), "window not restored");
        if (frame().frameNumber < 4 || frame().frameNumber == _last) {
            // Let ImGui finish its initial layout. A timer may also fire again
            // in the same event pump before the first restored presentation.
            schedule(20);
            return;
        }
        check(frame().sceneDrawCalls == 49, "incomplete grid");
        check(frame().guiDrawCalls != 0, "missing overlay");
        using AA = lug::Graphics::Renderer::Antialiasing;
        check(_app.getGraphics().getRenderer()->getAntialiasing() == (_msaa ? AA::MSAA4X : AA::NoAA), "AA mode");
        check(_window.getRenderViews().front()->getCamera()->getViewMatrix() == _pose, "camera jump");
        if (_last) {
            // ImGui accumulates the same frame intervals as the camera. This
            // also catches a long first tick if several frames preceded this timer.
            const auto visible = std::chrono::duration<double>(Clock::now() - _start).count();
            const auto advanced = ImGui::GetTime() - _guiTime;
            check(advanced <= visible + 0.01, "paused time included in animation");
            check(_window.getWidth() == materials::scene::width && _window.getHeight() == materials::scene::height,
                  "incorrect restored size");
            ++_restored;
            std::cout << "Restored " << _restored << " frames=" << frame().frameNumber - _last
                      << " animation_ms=" << advanced * 1000. << " visible_ms=" << visible * 1000.
                      << " last_dt_ms=" << frame().frameTimeMs << std::endl;
        }
        _last = frame().frameNumber;
        _guiTime = ImGui::GetTime();
        ShowWindow(_hwnd, SW_SHOWMINNOACTIVE);
        _hidden = true;
        // Include one prolonged pause and a burst of short pauses.
        schedule(_restored == 0 ? 5000 : _restored <= 5 ? 30 : 500);
    }

    Application& _app;
    lug::Graphics::Render::Window& _window;
    HWND _hwnd;
    bool _msaa;
    lug::Math::Mat4x4f _pose;
    Clock::time_point _start;
    uint64_t _last{0};
    double _guiTime{0.};
    unsigned _restored{0};
    bool _hidden{false};
    bool _closing{false};
    std::exception_ptr _failure;
};
} // namespace

void testWindowMinimization(Application& app, HWND hwnd, bool msaa) {
    Trial{app, hwnd, msaa}.run();
}
