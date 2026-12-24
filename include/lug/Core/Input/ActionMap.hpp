#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>
#include <lug/Core/Export.hpp>
#include <lug/Window/Keyboard.hpp>
#include <lug/Window/Mouse.hpp>

namespace lug {
namespace Core {
namespace Input {

// IDs are local to a map and stay valid across binding changes.
struct ActionId {
    uint32_t value{UINT32_MAX};
    explicit operator bool() const { return value != UINT32_MAX; }
    bool operator==(ActionId rhs) const { return value == rhs.value; }
    bool operator!=(ActionId rhs) const { return !(*this == rhs); }
};

struct Binding {
    enum class Type { KeyboardKey, KeyboardScanCode, MouseButton };

    static Binding key(Window::Keyboard::Key code) {
        return {Type::KeyboardKey, static_cast<int>(code)};
    }
    static Binding scan(Window::Keyboard::ScanCode code) {
        return {Type::KeyboardScanCode, static_cast<int>(code)};
    }
    static Binding mouse(Window::Mouse::Button button) {
        return {Type::MouseButton, static_cast<int>(button)};
    }

    bool operator==(Binding rhs) const { return type == rhs.type && code == rhs.code; }

    Type type;
    int code;
};

class LUG_CORE_API ActionMap {
public:
    ActionId registerAction(const std::string& name);
    ActionId getActionId(const std::string& name) const;
    bool hasAction(const std::string& name) const;
    const std::string& getActionName(ActionId action) const;
    const std::vector<ActionId>& getActions() const { return _ids; }

    bool bind(ActionId action, Binding binding);
    bool unbind(ActionId action, Binding binding);
    void clearBindings(ActionId action);
    void clearAllBindings();
    const std::vector<Binding>& getBindings(ActionId action) const;

    // A successful base load defines the defaults. Overrides replace only named actions.
    // Invalid files leave the previous bindings and defaults intact.
    bool loadFromFile(const std::string& filename);
    bool loadOverridesFromFile(const std::string& filename);
    bool saveToFile(const std::string& filename) const;
    void resetToDefaults();

private:
    bool load(const std::string& filename, bool overrides);
    std::unordered_map<std::string, ActionId> _byName;
    std::vector<std::string> _names;
    std::vector<ActionId> _ids;
    std::vector<std::vector<Binding>> _bindings;
    std::vector<std::vector<Binding>> _defaults;
};

} // Input
} // Core
} // lug
