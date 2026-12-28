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
    float elapsed = 0;
    uint32_t frames = 0;

    System::Clock clock;
    bool suspended = false;

    while (!_closed && _window && _window->isOpen()) {
        auto elapsedTime = clock.reset();

        _input.beginFrame();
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
            _window->waitForEvents();
            continue;
        }

        if (suspended) {
            // Neither camera motion nor frame statistics should include the wait.
            clock.reset();
            elapsedTime = System::Time{};
            elapsed = 0.f;
            frames = 0;
            suspended = false;
        }

        if (!beginFrame(elapsedTime)) {
            LUG_LOG.error("Application::run: Can't begin frame");
            return false;
        }

        onFrame(elapsedTime);

        if (!endFrame()) {
            LUG_LOG.error("Application::run: Can't end frame");
            return false;
        }

        elapsed += elapsedTime.getSeconds<float>();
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

bool Application::beginFrame(const lug::System::Time& elapsedTime) {
    return _graphics.getRenderer()->beginFrame(elapsedTime);
}

bool Application::endFrame() {
    return _graphics.getRenderer()->endFrame();
}

} // Core
} // lug
