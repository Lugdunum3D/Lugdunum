#include <lug/Core/FreeMovement.hpp>
#include <lug/System/Logger/Logger.hpp>
#include <lug/Math/Geometry/Trigonometry.hpp>

namespace lug {
namespace Core {

void FreeMovement::setEventSource(lug::Window::Window& eventSource, Input::InputManager& input) {
    _eventSource = &eventSource;
    _input = &input;
    auto& actions = input.getActionMap();
    _moveForward = actions.registerAction("Camera.MoveForward");
    _moveBackward = actions.registerAction("Camera.MoveBackward");
    _moveLeft = actions.registerAction("Camera.MoveLeft");
    _moveRight = actions.registerAction("Camera.MoveRight");
    _moveUp = actions.registerAction("Camera.MoveUp");
    _moveDown = actions.registerAction("Camera.MoveDown");
    _captureMouse = actions.registerAction("Camera.CaptureMouse");
    _releaseMouse = actions.registerAction("Camera.ReleaseMouse");
}

void FreeMovement::onFrame(const System::Time& elapsedTime) {
    if (_eventSource == nullptr) {
        LUG_LOG.warn("FreeMovement::onFrame: No event source, call setEventSource()");
        return;
    }

    if (!_input->hasFocus() || _input->isMouseCaptured() || _input->wasPressed(_releaseMouse)) {
        if (_hasFocus) {
            _eventSource->setMouseCursorVisible(true);
            _hasFocus = false;
        }
    }
    if (!_input->hasFocus()) {
        return;
    }

    const float distance = _speed * elapsedTime.getMilliseconds<float>();
    const int x = _input->isDown(_moveRight) - _input->isDown(_moveLeft);
    const int y = _input->isDown(_moveUp) - _input->isDown(_moveDown);
    const int z = _input->isDown(_moveBackward) - _input->isDown(_moveForward);
    if (x || y || z) {
        _target->translate({distance * x, distance * y, distance * z});
    }

    // GamePad Movement
    {
        float axisLeftX = _eventSource->_gamePadState.axisLeft.x();
        float axisLeftY = _eventSource->_gamePadState.axisLeft.y();

        if (axisLeftX) {
            _target->translate({ ((axisLeftX > 0) ? 1 : -1) * _speed * 0.5f * elapsedTime.getMilliseconds<float>(), 0.0f, 0.0f});
        }
        if (axisLeftY) {
            _target->translate({0.0f, 0.0f, ((axisLeftY > 0) ? 1 : -1) * _speed * 0.5f * elapsedTime.getMilliseconds<float>()});
        }
    }
    // GamePad View
    {
        float axisRightX = _eventSource->_gamePadState.axisRight.x();
        float axisRightY = _eventSource->_gamePadState.axisRight.y();

        if (axisRightX || axisRightY) {
            _target->rotate(-_speed * axisRightX, {0, 1, 0}, lug::Graphics::Node::TransformSpace::World);
            _target->rotate(-_speed * axisRightY, {1, 0, 0});
        }
    }
    // TouchScreen
    {
        if (_eventSource->_touchScreenState.drag) {
            _target->rotate(-_speed * _eventSource->_touchScreenState.coordinates[0].x(), {0, 1, 0}, lug::Graphics::Node::TransformSpace::World);
            _target->rotate(-_speed * _eventSource->_touchScreenState.coordinates[0].y(), {1, 0, 0});
        }
    }

    if (_input->wasPressed(_captureMouse) && !_input->isMouseCaptured() && !_hasFocus) {
        _lastMousePos = _input->getMousePosition();
        _hasFocus = true;
        _eventSource->setMouseCursorVisible(false);
    }

    if (_hasFocus) {
        auto mousePos = _input->getMousePosition();

        // Only if the mouse moved since the last time
        if (_lastMousePos != mousePos) {
            Math::Vec2i delta = mousePos - _lastMousePos;
            _lastMousePos = mousePos;

            // Rotate in world space to freeze the rotation on the X axis
            _target->rotate(_speed * 0.4f * -delta.x(), {0, 1, 0}, lug::Graphics::Node::TransformSpace::World);
            _target->rotate(_speed * 0.4f * -delta.y(), {1, 0, 0});

            Math::Vec2i windowSize = _eventSource->getWindowSize();

            // If the mouse escapes a 30% zone on the edges of the screen, we reset-it on the middle
            if (mousePos.x() < windowSize.width() * 0.30 || mousePos.x() > windowSize.width() * 0.70
                || mousePos.y() < windowSize.height() * 0.30 || mousePos.y() > windowSize.height() * 0.70) {
                Math::Vec2i middle{windowSize.width() / 2, windowSize.height() / 2};
                _eventSource->setMousePos(middle);
                _lastMousePos = middle;
            }
        }
    }
}

}
}

