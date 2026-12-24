#include <lug/Core/Input/InputManager.hpp>
#include <algorithm>

namespace lug {
namespace Core {
namespace Input {

const ActionState& InputManager::getState(ActionId action) const {
    static const ActionState inactive{};
    return action.value < _states.size() ? _states[action.value] : inactive;
}

bool InputManager::isActive(Binding binding) const {
    if (binding.type == Binding::Type::MouseButton) {
        return std::find(_buttons.begin(), _buttons.end(), static_cast<Window::Mouse::Button>(binding.code)) != _buttons.end();
    }
    for (const auto& key : _keys) {
        if (binding.type == Binding::Type::KeyboardKey ?
            binding == Binding::key(key.code) : binding == Binding::scan(key.scanCode)) {
            return true;
        }
    }
    return false;
}

void InputManager::updateActions(bool recordEdges) {
    _states.resize(_actions.getActions().size());
    for (auto id : _actions.getActions()) {
        auto& state = _states[id.value];
        const auto& bindings = _actions.getBindings(id);
        const bool down = std::any_of(bindings.begin(), bindings.end(), [this](Binding b) { return isActive(b); });
        if (down != state.down) {
            state.down = down;
            if (recordEdges) {
                (down ? state.pressed : state.released) = true;
            } else {
                // Capture and rebinding must not synthesize button clicks.
                state.pressed = state.released = false;
            }
        }
    }
}

void InputManager::beginFrame() {
    _delta = Math::Vec2i{0, 0};
    _scroll = Math::Vec2f{0.0f, 0.0f};
    for (auto& state : _states) {
        state.pressed = state.released = false;
    }
    updateActions(false);
}

void InputManager::reset() {
    _keys.clear();
    _buttons.clear();
    _hasPosition = false;
    beginFrame();
}

void InputManager::setKeyboardCaptured(bool captured) {
    if (captured && !_keyboardCaptured) {
        _keys.clear();
        updateActions(false);
    }
    _keyboardCaptured = captured;
}

void InputManager::setMouseCaptured(bool captured) {
    if (captured && !_mouseCaptured) {
        _buttons.clear();
        _delta = Math::Vec2i{0, 0};
        _scroll = Math::Vec2f{0.0f, 0.0f};
        updateActions(false);
    }
    _mouseCaptured = captured;
}

void InputManager::processEvent(const Window::Event& event) {
    using Type = Window::Event::Type;
    if (event.type == Type::FocusLost || event.type == Type::FocusGained) {
        _focused = event.type == Type::FocusGained;
        reset();
        return;
    }
    if (!_focused) {
        return;
    }

    switch (event.type) {
        case Type::KeyPressed:
        case Type::KeyReleased: {
            if (_keyboardCaptured || (event.type == Type::KeyPressed && event.key.repeat)) {
                return;
            }
            // Pair release with the original physical press even if the layout changed.
            const auto it = std::find_if(_keys.begin(), _keys.end(), [&](const Window::KeyEvent& key) {
                return event.key.scanCode != Window::Keyboard::ScanCode::Unknown ?
                    key.scanCode == event.key.scanCode : key.code == event.key.code;
            });
            if (event.type == Type::KeyPressed && it == _keys.end()) {
                _keys.push_back(event.key);
            } else if (event.type == Type::KeyReleased && it != _keys.end()) {
                _keys.erase(it);
            }
            updateActions(true);
            break;
        }
        case Type::ButtonPressed:
        case Type::ButtonReleased: {
            _position = Math::Vec2i{event.mouse.coord.x, event.mouse.coord.y};
            _hasPosition = true;
            if (_mouseCaptured) {
                return;
            }
            const auto it = std::find(_buttons.begin(), _buttons.end(), event.mouse.code);
            if (event.type == Type::ButtonPressed && it == _buttons.end()) {
                _buttons.push_back(event.mouse.code);
            } else if (event.type == Type::ButtonReleased && it != _buttons.end()) {
                _buttons.erase(it);
            }
            updateActions(true);
            break;
        }
        case Type::MouseEnter:
        case Type::MouseMoved: {
            const Math::Vec2i position{event.mouse.coord.x, event.mouse.coord.y};
            if (_hasPosition && !_mouseCaptured && event.type == Type::MouseMoved) {
                _delta += position - _position;
            }
            _position = position;
            _hasPosition = true;
            break;
        }
        case Type::MouseWheel:
            if (!_mouseCaptured) {
                _scroll.x() += static_cast<float>(event.mouse.scrollOffset.xOffset);
                _scroll.y() += static_cast<float>(event.mouse.scrollOffset.yOffset);
            }
            break;
        default:
            break;
    }
}

} // Input
} // Core
} // lug
