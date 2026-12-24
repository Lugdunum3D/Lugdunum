#include <lug/Graphics/Vulkan/Gui.hpp>
#include <imgui.h>
#include <cfloat>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace {

ImGuiKey toImGuiKey(Window::Keyboard::Key key) {
    using Key = Window::Keyboard::Key;
    if (key >= Key::A && key <= Key::Z) {
        return static_cast<ImGuiKey>(ImGuiKey_A + static_cast<int>(key) - static_cast<int>(Key::A));
    }
    if (key >= Key::Num0 && key <= Key::Num9) {
        return static_cast<ImGuiKey>(ImGuiKey_0 + static_cast<int>(key) - static_cast<int>(Key::Num0));
    }
    if (key >= Key::Numpad0 && key <= Key::Numpad9) {
        return static_cast<ImGuiKey>(ImGuiKey_Keypad0 + static_cast<int>(key) - static_cast<int>(Key::Numpad0));
    }
    if (key >= Key::F1 && key <= Key::F15) {
        return static_cast<ImGuiKey>(ImGuiKey_F1 + static_cast<int>(key) - static_cast<int>(Key::F1));
    }

    switch (key) {
        case Key::Tab: return ImGuiKey_Tab;
        case Key::Left: return ImGuiKey_LeftArrow;
        case Key::Right: return ImGuiKey_RightArrow;
        case Key::Up: return ImGuiKey_UpArrow;
        case Key::Down: return ImGuiKey_DownArrow;
        case Key::PageUp: return ImGuiKey_PageUp;
        case Key::PageDown: return ImGuiKey_PageDown;
        case Key::Home: return ImGuiKey_Home;
        case Key::End: return ImGuiKey_End;
        case Key::Insert: return ImGuiKey_Insert;
        case Key::Delete: return ImGuiKey_Delete;
        case Key::BackSpace: return ImGuiKey_Backspace;
        case Key::Space: return ImGuiKey_Space;
        case Key::Return: return ImGuiKey_Enter;
        case Key::Escape: return ImGuiKey_Escape;
        case Key::LControl: return ImGuiKey_LeftCtrl;
        case Key::RControl: return ImGuiKey_RightCtrl;
        case Key::LShift: return ImGuiKey_LeftShift;
        case Key::RShift: return ImGuiKey_RightShift;
        case Key::LAlt: return ImGuiKey_LeftAlt;
        case Key::RAlt: return ImGuiKey_RightAlt;
        case Key::LSystem: return ImGuiKey_LeftSuper;
        case Key::RSystem: return ImGuiKey_RightSuper;
        case Key::Menu: return ImGuiKey_Menu;
        case Key::Quote: return ImGuiKey_Apostrophe;
        case Key::Comma: return ImGuiKey_Comma;
        case Key::Dash: return ImGuiKey_Minus;
        case Key::Period: return ImGuiKey_Period;
        case Key::Slash: return ImGuiKey_Slash;
        case Key::SemiColon: return ImGuiKey_Semicolon;
        case Key::Equal: return ImGuiKey_Equal;
        case Key::LBracket: return ImGuiKey_LeftBracket;
        case Key::BackSlash: return ImGuiKey_Backslash;
        case Key::RBracket: return ImGuiKey_RightBracket;
        case Key::Tilde: return ImGuiKey_GraveAccent;
        case Key::CapsLock: return ImGuiKey_CapsLock;
        case Key::Pause: return ImGuiKey_Pause;
        case Key::Divide: return ImGuiKey_KeypadDivide;
        case Key::Multiply: return ImGuiKey_KeypadMultiply;
        case Key::Subtract: return ImGuiKey_KeypadSubtract;
        case Key::Add: return ImGuiKey_KeypadAdd;
        default: return ImGuiKey_None;
    }
}

} // namespace

void Gui::processEvent(const lug::Window::Event& event) {
    using Type = Window::Event::Type;
    using Button = Window::Mouse::Button;
    ImGui::SetCurrentContext(_context);
    ImGuiIO& io = ImGui::GetIO();

    // Always feed the UI. Core decides whether the application can also act on the event.
    switch (event.type) {
        case Type::KeyPressed:
        case Type::KeyReleased: {
            if (event.key.repeat) {
                break;
            }
            io.AddKeyEvent(ImGuiMod_Ctrl, event.key.ctrl);
            io.AddKeyEvent(ImGuiMod_Shift, event.key.shift);
            io.AddKeyEvent(ImGuiMod_Alt, event.key.alt);
            io.AddKeyEvent(ImGuiMod_Super, event.key.system);
            const auto key = toImGuiKey(event.key.code);
            if (key != ImGuiKey_None) {
                io.AddKeyEvent(key, event.type == Type::KeyPressed);
            }
            break;
        }
        case Type::CharEntered:
#if defined(LUG_SYSTEM_WINDOWS)
            io.AddInputCharacterUTF16(static_cast<ImWchar16>(event.character.val));
#else
            io.AddInputCharacter(static_cast<unsigned int>(event.character.val));
#endif
            break;
        case Type::MouseMoved:
        case Type::MouseEnter:
        case Type::ButtonPressed:
        case Type::ButtonReleased:
            io.AddMouseSourceEvent(ImGuiMouseSource_Mouse);
            io.AddMousePosEvent(static_cast<float>(event.mouse.coord.x), static_cast<float>(event.mouse.coord.y));
            if ((event.type == Type::ButtonPressed || event.type == Type::ButtonReleased) &&
                event.mouse.code >= Button::Left && event.mouse.code <= Button::XButton2) {
                const int index = static_cast<int>(event.mouse.code) - static_cast<int>(Button::Left);
                io.AddMouseButtonEvent(index, event.type == Type::ButtonPressed);
            }
            break;
        case Type::MouseLeave:
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
            break;
        case Type::MouseWheel:
            io.AddMouseWheelEvent(static_cast<float>(event.mouse.scrollOffset.xOffset),
                                  static_cast<float>(event.mouse.scrollOffset.yOffset));
            break;
        case Type::TouchScreenChange: {
            const auto& touch = event.touchScreen;
            io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
            io.AddMousePosEvent(touch.coordinates[0].x(), touch.coordinates[0].y());
            io.AddMouseButtonEvent(0, touch.drag && touch.state != Window::TouchScreenEvent::GestureState::End);
            break;
        }
        case Type::FocusLost:
        case Type::FocusGained:
            io.AddFocusEvent(event.type == Type::FocusGained);
            break;
        default:
            break;
    }
}

} // Vulkan
} // Graphics
} // lug
