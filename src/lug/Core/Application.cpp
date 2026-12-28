#include <chrono>
#include <thread>
#include <lug/Core/Application.hpp>
#include <lug/System/Clock.hpp>
#include <lug/System/Logger/Logger.hpp>

namespace lug {
namespace Core {

Application::Application(const Application::Info& info) : _info{info}, _graphics{info.name, info.version} {}

bool Application::init(int argc, char* argv[]) {
    return beginInit(argc, argv) && finishInit();
}

bool Application::beginInit(int argc, char* argv[]) {
    // TODO: Use argc and argv to parse the command line
    (void)(argc);
    (void)(argv);

    if (!_graphics.beginInit(_graphicsInitInfo)) {
        return false;
    }

    return true;
}

bool Application::finishInit() {
    if (!_graphics.finishInit()) {
        return false;
    }

    _window = _graphics.getRenderer()->createWindow(_renderWindowInitInfo);

    if (!_window) {
        return false;
    }

    return true;
}

bool Application::run() {
    using Graphics::FrameStatus;
    auto* renderer = _graphics.getRenderer();
    float elapsed = 0;
    uint32_t frames = 0;

    System::Clock clock;
    bool suspended = false;
    bool retry = false;

    while (!_closed && _window && _window->isOpen()) {
        auto elapsedTime = clock.reset();

        // Keep input edges until onFrame has consumed them.
        if (!retry) {
            _input.beginFrame();
        }
        _input.setKeyboardCaptured(_window->isKeyboardCaptured());
        _input.setMouseCaptured(_window->isMouseCaptured());

        // Poll events
        {
            lug::Window::Event event;

            while (_window->pollEvent(event)) {
                // Always drain releases and window events, including during UI capture.
                _input.processEvent(event);
                using Type = lug::Window::Event::Type;
                const bool keyboard = event.type == Type::KeyPressed || event.type == Type::KeyReleased ||
                                      event.type == Type::CharEntered;
                const bool mouse = event.type == Type::ButtonPressed || event.type == Type::ButtonReleased ||
                                   event.type == Type::MouseMoved || event.type == Type::MouseWheel;
                if (!(keyboard && _input.isKeyboardCaptured()) && !(mouse && _input.isMouseCaptured())) {
                    onEvent(event);
                }
            }
        }

        // A Close or Destroy event must also end a suspended application.
        if (_closed || !_window->isOpen()) {
            break;
        }

        if (_window->isMinimized() || !_window->getWidth() || !_window->getHeight()) {
            suspended = true;
            retry = false;
            _window->waitForEvents();
            continue;
        }

        if (suspended) {
            // Neither camera motion nor frame statistics should include the wait.
            clock.reset();
            elapsedTime = System::Time{};
            elapsed = 0.f;
            frames = 0;
        }

        elapsed += elapsedTime.getSeconds<float>();
        const auto begin = renderer->beginFrame(elapsedTime);
        if (begin == FrameStatus::Deferred) {
            // A drawable window can temporarily have no usable surface. Avoid
            // spinning on repeated immediate failures without waiting for a resize.
            if (retry && clock.getElapsedTime().getMilliseconds<float>() < 10.f) {
                std::this_thread::sleep_for(std::chrono::milliseconds{10});
            }
            retry = true;
            continue;
        }
        if (begin == FrameStatus::Error) {
            LUG_LOG.error("Application::run: Can't begin frame");
            return false;
        }

        suspended = false;
        retry = false;
        onFrame(elapsedTime);

        const auto end = renderer->endFrame();
        if (end == FrameStatus::Deferred) {
            // The simulation already advanced, but this presentation did not count.
            continue;
        }
        if (end == FrameStatus::Error) {
            LUG_LOG.error("Application::run: Can't end frame");
            return false;
        }

        frames++;

        if (elapsed >= 1.0f) {
            LUG_LOG.info("FPS: {}", frames / elapsed);
            frames = 0;
            elapsed = 0;
        }
    }

    return true;
}

void Application::close() {
    _closed = true;
}

} // Core
} // lug
