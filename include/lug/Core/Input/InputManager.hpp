#pragma once

#include <lug/Core/Input/ActionMap.hpp>
#include <lug/Window/Event.hpp>

namespace lug {
namespace Core {
namespace Input {

// An action can be pressed and released within a single frame.
struct ActionState {
    bool down{false};
    bool pressed{false};
    bool released{false};
};

class LUG_CORE_API InputManager {
public:
    ActionMap& getActionMap() { return _actions; }
    const ActionMap& getActionMap() const { return _actions; }

    const ActionState& getState(ActionId action) const;
    bool isDown(ActionId action) const { return getState(action).down; }
    bool wasPressed(ActionId action) const { return getState(action).pressed; }
    bool wasReleased(ActionId action) const { return getState(action).released; }

    const Math::Vec2i& getMousePosition() const { return _position; }
    const Math::Vec2i& getMouseDelta() const { return _delta; }
    const Math::Vec2f& getScrollDelta() const { return _scroll; }

    void setKeyboardCaptured(bool captured);
    void setMouseCaptured(bool captured);
    bool isKeyboardCaptured() const { return _keyboardCaptured; }
    bool isMouseCaptured() const { return _mouseCaptured; }
    bool hasFocus() const { return _focused; }

    // Application calls beginFrame before draining the window's event queue.
    void beginFrame();
    void processEvent(const Window::Event& event);
    void reset();

private:
    bool isActive(Binding binding) const;
    void updateActions(bool recordEdges);

    ActionMap _actions;
    std::vector<ActionState> _states;
    std::vector<Window::KeyEvent> _keys;
    std::vector<Window::Mouse::Button> _buttons;
    Math::Vec2i _position{0, 0};
    Math::Vec2i _delta{0, 0};
    Math::Vec2f _scroll{0.0f, 0.0f};
    bool _hasPosition{false};
    bool _keyboardCaptured{false};
    bool _mouseCaptured{false};
    bool _focused{true};
};

} // Input
} // Core
} // lug
