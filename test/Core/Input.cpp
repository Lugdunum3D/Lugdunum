#include <lug/Core/Input/InputManager.hpp>
#include <lug/Window/ScanCode.hpp>
#include <cstdio>
#include <fstream>
#include <iostream>

using namespace lug::Core::Input;
using namespace lug::Window;
using Key = Keyboard::Key;
using Scan = Keyboard::ScanCode;
using Type = Event::Type;

// These checks must run in Release builds too.
#define CHECK(condition) do { if (!(condition)) { \
    std::cerr << "Input check failed on line " << __LINE__ << ": " #condition << '\n'; \
    return 1; \
} } while (false)

static Event key(Type type, Key code, Scan scan = Scan::Unknown, bool repeat = false) {
    Event event{};
    event.type = type;
    event.key.code = code;
    event.key.scanCode = scan;
    event.key.repeat = repeat;
    return event;
}

int main(int argc, char** argv) {
    CHECK(argc == 2);
    CHECK(priv::scanCodeFromSet1(0x11, false) == Scan::W);
    CHECK(priv::scanCodeFromSet1(0x1e, false) == Scan::A);
    CHECK(priv::scanCodeFromSet1(0x1f, false) == Scan::S);
    CHECK(priv::scanCodeFromSet1(0x20, false) == Scan::D);
    CHECK(priv::scanCodeFromSet1(0x11, true) == Scan::Unknown);
    CHECK(priv::scanCodeFromSet1(0x39, false) == Scan::Unknown);
    InputManager input;
    auto& map = input.getActionMap();
    for (auto name : {
        "Application.Quit",
        "Camera.MoveForward", "Camera.MoveBackward", "Camera.MoveLeft", "Camera.MoveRight",
        "Camera.MoveUp", "Camera.MoveDown", "Camera.CaptureMouse", "Camera.ReleaseMouse",
        "Renderer.PreviousDisplayMode", "Renderer.NextDisplayMode", "Renderer.ToggleBloom",
        "Renderer.IncreaseBloomThreshold", "Renderer.DecreaseBloomThreshold", "Debug.ToggleGui"
    }) {
        CHECK(map.registerAction(name));
    }
    const auto quit = map.getActionId("Application.Quit");
    const auto forward = map.getActionId("Camera.MoveForward");
    const auto bloom = map.getActionId("Renderer.ToggleBloom");
    CHECK(forward == map.registerAction("Camera.MoveForward"));
    CHECK(!map.hasAction("Missing"));
    CHECK(map.loadFromFile(argv[1]));
    CHECK(map.getBindings(forward).size() == 2);
    CHECK(!map.bind(forward, Binding::key(Key::Up)));

    // French Z and US W share a physical position. Repeated presses and a
    // second binding must not produce extra edges.
    input.beginFrame();
    input.processEvent(key(Type::KeyPressed, Key::Z, Scan::W));
    CHECK(input.wasPressed(forward) && input.isDown(forward));
    input.beginFrame();
    input.processEvent(key(Type::KeyPressed, Key::Z, Scan::W, true));
    input.processEvent(key(Type::KeyPressed, Key::Up));
    CHECK(!input.wasPressed(forward) && input.isDown(forward));
    input.processEvent(key(Type::KeyReleased, Key::Z, Scan::W));
    CHECK(!input.wasReleased(forward) && input.isDown(forward));
    input.processEvent(key(Type::KeyReleased, Key::Up));
    CHECK(input.wasReleased(forward) && !input.isDown(forward));
    input.beginFrame();
    input.processEvent(key(Type::KeyPressed, Key::W, Scan::W));
    CHECK(input.wasPressed(forward) && !input.wasReleased(forward));
    input.processEvent(key(Type::KeyReleased, Key::Z, Scan::W));
    CHECK(input.wasReleased(forward) && !input.isDown(forward));

    input.processEvent(key(Type::KeyPressed, Key::B, Scan::B));
    input.processEvent(key(Type::KeyReleased, Key::B, Scan::B));
    CHECK(input.wasPressed(bloom) && input.wasReleased(bloom) && !input.isDown(bloom));
    input.beginFrame();
    CHECK(!input.wasPressed(bloom) && !input.wasReleased(bloom));

    // Capture cancels gameplay without triggering release actions.
    input.processEvent(key(Type::KeyPressed, Key::Up));
    input.setKeyboardCaptured(true);
    CHECK(!input.isDown(forward) && !input.wasPressed(forward) && !input.wasReleased(forward));
    input.processEvent(key(Type::KeyPressed, Key::B));
    CHECK(!input.wasPressed(bloom));
    input.processEvent(key(Type::KeyPressed, Key::Escape));
    input.processEvent(key(Type::KeyReleased, Key::Escape));
    CHECK(!input.wasPressed(quit));
    input.setKeyboardCaptured(false);
    input.processEvent(key(Type::KeyPressed, Key::Escape));
    input.processEvent(key(Type::KeyReleased, Key::Escape));
    CHECK(input.wasPressed(quit) && !input.isDown(quit));
    input.processEvent(key(Type::KeyPressed, Key::Up, Scan::Unknown, true));
    CHECK(!input.isDown(forward));
    input.processEvent(key(Type::KeyReleased, Key::Up));
    input.processEvent(key(Type::KeyPressed, Key::Up));
    Event event{};
    event.type = Type::FocusLost;
    input.processEvent(event);
    CHECK(!input.hasFocus() && !input.isDown(forward));
    input.processEvent(key(Type::KeyPressed, Key::B));
    CHECK(!input.isDown(bloom));
    event.type = Type::FocusGained;
    input.processEvent(event);
    CHECK(input.hasFocus() && !input.isDown(forward));

    const auto click = Binding::mouse(Mouse::Button::Right);
    CHECK(map.bind(bloom, click));
    input.beginFrame();
    event.type = Type::ButtonPressed;
    event.mouse = {};
    event.mouse.code = Mouse::Button::Right;
    event.mouse.coord = {10, 12};
    input.processEvent(event);
    CHECK(input.wasPressed(bloom));
    event.type = Type::MouseMoved;
    event.mouse.coord = {16, 10};
    input.processEvent(event);
    CHECK(input.getMouseDelta().x() == 6 && input.getMouseDelta().y() == -2);
    event.type = Type::MouseWheel;
    event.mouse.scrollOffset = {0.0, 0.5};
    input.processEvent(event);
    input.processEvent(event);
    CHECK(input.getScrollDelta().y() == 1.0f);
    input.setMouseCaptured(true);
    CHECK(!input.isDown(bloom) && input.getScrollDelta().y() == 0.0f);
    event.type = Type::ButtonPressed;
    event.mouse.code = Mouse::Button::Right;
    input.processEvent(event);
    CHECK(!input.isDown(bloom));
    input.setMouseCaptured(false);
    input.processEvent(event);
    CHECK(input.isDown(bloom));
    event.type = Type::ButtonReleased;
    input.processEvent(event);
    CHECK(input.wasReleased(bloom) && !input.isDown(bloom));
    CHECK(map.unbind(bloom, click));
    CHECK(!map.unbind(bloom, click));

    const char* local = "lug-input-test-override.ini";
    std::ofstream(local) << "[Camera]\nMoveForward = Key.E, Mouse.Right\nMoveDown =\n";
    CHECK(map.loadOverridesFromFile(local));
    CHECK(map.getActionId("Camera.MoveForward") == forward);
    CHECK(map.getBindings(map.getActionId("Camera.MoveDown")).empty());
    CHECK(map.getBindings(bloom).size() == 1);
    input.beginFrame();
    input.processEvent(key(Type::KeyPressed, Key::E));
    CHECK(input.isDown(forward));
    CHECK(map.saveToFile(local));
    map.clearAllBindings();
    CHECK(map.loadOverridesFromFile(local));
    CHECK(map.getBindings(forward).size() == 2 && map.getBindings(forward)[1] == click);
    for (auto invalid : {"Key.Nothing", "Mouse.Unknown", "Key.A,", "Key.A, Key.A"}) {
        std::ofstream(local) << "[Camera]\nMoveLeft = Key.Y\nMoveForward = " << invalid << '\n';
        CHECK(!map.loadOverridesFromFile(local));
        CHECK(map.getBindings(forward)[0] == Binding::key(Key::E));
        CHECK(map.getBindings(map.getActionId("Camera.MoveLeft"))[0] == Binding::scan(Scan::A));
    }
    CHECK(std::remove(local) == 0);
    map.resetToDefaults();
    input.beginFrame();
    CHECK(!input.isDown(forward) && !input.wasReleased(forward));
    CHECK(map.getBindings(forward)[0] == Binding::scan(Scan::W));
    std::cout << "Input checks passed\n";
    return 0;
}
