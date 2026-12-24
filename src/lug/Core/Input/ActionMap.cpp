#include <lug/Core/Input/ActionMap.hpp>
#include <lug/System/Logger/Logger.hpp>
#include <algorithm>
#include <fstream>
#include <set>

namespace lug {
namespace Core {
namespace Input {
namespace {

// Stable file names, indexed by the corresponding Window enum.
const char* const keyNames[] = {
    "Unknown", "A", "B", "C", "D", "E", "F",
    "G", "H", "I", "J", "K", "L", "M",
    "N", "O", "P", "Q", "R", "S", "T",
    "U", "V", "W", "X", "Y", "Z", "Num0",
    "Num1", "Num2", "Num3", "Num4", "Num5", "Num6", "Num7",
    "Num8", "Num9", "LControl", "LShift", "LAlt", "LSystem", "RControl",
    "RShift", "RAlt", "RSystem", "Menu", "LBracket", "RBracket", "SemiColon",
    "Comma", "Period", "Quote", "Slash", "BackSlash", "Tilde", "Equal",
    "Dash", "Space", "Return", "BackSpace", "Tab", "PageUp", "PageDown",
    "End", "Home", "Insert", "Delete", "Add", "Subtract", "Multiply",
    "Divide", "Left", "Right", "Up", "Down", "Pause", "CapsLock",
    "Escape", "Twosuperior", "Ampersand", "Eacute", "QuoteDouble", "LParen", "Egrave",
    "Underscore", "Ccedilla", "Agrave", "RParen", "DeadCircumflex", "Ugrave", "Asterisk",
    "Dollar", "Colon", "Exclam", "Less", "Greater", "Numpad0", "Numpad1",
    "Numpad2", "Numpad3", "Numpad4", "Numpad5", "Numpad6", "Numpad7", "Numpad8",
    "Numpad9", "F1", "F2", "F3", "F4", "F5", "F6",
    "F7", "F8", "F9", "F10", "F11", "F12", "F13",
    "F14", "F15"
};
static_assert(sizeof(keyNames) / sizeof(*keyNames) == static_cast<int>(Window::Keyboard::Key::ENUM_LENGTH),
              "Update the input file key names");
// The ScanCode enum shares Key's contiguous A..Z and Num0..Num9 ranges.
static_assert(static_cast<int>(Window::Keyboard::ScanCode::Num9) == static_cast<int>(Window::Keyboard::Key::Num9),
              "Keep scan-code names in sync with key names");
const char* const mouseNames[] = {"Unknown", "Left", "Right", "Middle", "XButton1", "XButton2"};

struct Names {
    const char* prefix;
    const char* const* names;
    int count;
};

const Names bindingTypes[] = {
    {"Key.", keyNames, static_cast<int>(Window::Keyboard::Key::ENUM_LENGTH)},
    {"Scan.", keyNames, static_cast<int>(Window::Keyboard::ScanCode::ENUM_LENGTH)},
    {"Mouse.", mouseNames, static_cast<int>(Window::Mouse::Button::XButton2) + 1}
};

bool valid(Binding binding) {
    const auto type = static_cast<size_t>(binding.type);
    return type < sizeof(bindingTypes) / sizeof(*bindingTypes) &&
           binding.code > 0 && binding.code < bindingTypes[type].count;
}

bool parseBinding(const std::string& token, Binding& binding) {
    for (size_t type = 0; type < sizeof(bindingTypes) / sizeof(*bindingTypes); ++type) {
        const auto& table = bindingTypes[type];
        if (token.find(table.prefix) != 0) {
            continue;
        }
        const auto name = token.substr(token.find('.') + 1);
        for (int i = 1; i < table.count; ++i) {
            if (name == table.names[i]) {
                binding = {static_cast<Binding::Type>(type), i};
                return true;
            }
        }
    }
    return false;
}

std::string trim(const std::string& text) {
    auto first = text.find_first_not_of(" \t\r");
    if (first == std::string::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

} // namespace

ActionId ActionMap::registerAction(const std::string& name) {
    if (name.empty() || name.front() == '.' || name.back() == '.' ||
        name.find_first_of(" \t\r\n[]=,;#") != std::string::npos) {
        return {};
    }
    const auto existing = getActionId(name);
    if (existing) {
        return existing;
    }

    const ActionId id{static_cast<uint32_t>(_ids.size())};
    _ids.push_back(id);
    _names.push_back(name);
    _byName.emplace(name, id);
    _bindings.emplace_back();
    _defaults.emplace_back();
    return id;
}

ActionId ActionMap::getActionId(const std::string& name) const {
    auto it = _byName.find(name);
    return it != _byName.end() ? it->second : ActionId{};
}

bool ActionMap::hasAction(const std::string& name) const {
    return static_cast<bool>(getActionId(name));
}

const std::string& ActionMap::getActionName(ActionId action) const {
    return _names.at(action.value);
}

const std::vector<Binding>& ActionMap::getBindings(ActionId action) const {
    return _bindings.at(action.value);
}

bool ActionMap::bind(ActionId action, Binding binding) {
    if (!valid(binding) || action.value >= _bindings.size()) {
        return false;
    }
    auto& bindings = _bindings[action.value];
    if (std::find(bindings.begin(), bindings.end(), binding) != bindings.end()) {
        return false;
    }
    bindings.push_back(binding);
    return true;
}

bool ActionMap::unbind(ActionId action, Binding binding) {
    if (action.value >= _bindings.size()) {
        return false;
    }
    auto& bindings = _bindings[action.value];
    auto it = std::find(bindings.begin(), bindings.end(), binding);
    if (it == bindings.end()) {
        return false;
    }
    bindings.erase(it);
    return true;
}

void ActionMap::clearBindings(ActionId action) {
    _bindings.at(action.value).clear();
}

void ActionMap::clearAllBindings() {
    for (auto& bindings : _bindings) {
        bindings.clear();
    }
}

void ActionMap::resetToDefaults() {
    _bindings = _defaults;
}

bool ActionMap::loadFromFile(const std::string& filename) {
    return load(filename, false);
}

bool ActionMap::loadOverridesFromFile(const std::string& filename) {
    return load(filename, true);
}

bool ActionMap::load(const std::string& filename, bool overrides) {
    std::ifstream file(filename);
    if (!file) {
        LUG_LOG.error("ActionMap: cannot open {}", filename);
        return false;
    }

    // Only publish the new bindings once the entire file has been validated.
    auto next = _defaults;
    if (!overrides) {
        next.assign(_ids.size(), {});
    }
    std::set<std::string> seen;
    std::string line, section;
    size_t number = 0;
    while (std::getline(file, line)) {
        ++number;
        if (number == 1 && line.compare(0, 3, "\xEF\xBB\xBF") == 0) {
            line.erase(0, 3);
        }
        line = trim(line.substr(0, line.find_first_of(";#")));
        if (line.empty()) {
            continue;
        }
        if (line.front() == '[' && line.back() == ']' && line.size() > 2) {
            section = trim(line.substr(1, line.size() - 2));
            if (section.empty() || section.find_first_of("[] \t=") != std::string::npos) {
                LUG_LOG.error("{}:{}: invalid input section", filename, number);
                return false;
            }
            continue;
        }
        const auto equals = line.find('=');
        const auto name = (section.empty() ? "" : section + ".") + trim(line.substr(0, equals));
        const auto id = getActionId(name);
        if (equals == std::string::npos || !id || !seen.insert(name).second) {
            LUG_LOG.error("{}:{}: missing '=', unknown or duplicate action '{}'", filename, number, name);
            return false;
        }
        auto& bindings = next[id.value];
        bindings.clear();
        const auto value = trim(line.substr(equals + 1));
        if (value.empty()) {
            continue; // An explicit empty value disables this action.
        }
        size_t start = 0;
        for (;;) {
            const auto comma = value.find(',', start);
            const auto token = trim(value.substr(start, comma - start));
            Binding binding{};
            if (!parseBinding(token, binding) ||
                std::find(bindings.begin(), bindings.end(), binding) != bindings.end()) {
                LUG_LOG.error("{}:{}: invalid or duplicate binding '{}'", filename, number, token);
                return false;
            }
            bindings.push_back(binding);
            if (comma == std::string::npos) {
                break;
            }
            start = comma + 1;
        }
    }
    if (!file.eof() || file.bad()) {
        LUG_LOG.error("ActionMap: cannot read {}", filename);
        return false;
    }
    if (!overrides) {
        _defaults = next;
    }
    _bindings.swap(next);
    return true;
}

bool ActionMap::saveToFile(const std::string& filename) const {
    std::ofstream file(filename);
    // Write ungrouped names before the first section.
    std::set<std::string> sections;
    for (const auto& name : _names) {
        const auto dot = name.find('.');
        sections.insert(dot == std::string::npos ? "" : name.substr(0, dot));
    }
    for (const auto& section : sections) {
        const auto prefix = section.empty() ? std::string{} : section + ".";
        if (!section.empty()) {
            file << '[' << section << "]\n";
        }
        for (const auto id : _ids) {
            const auto& name = getActionName(id);
            if (section.empty() ? name.find('.') != std::string::npos : name.find(prefix) != 0) {
                continue;
            }
            file << name.substr(prefix.size()) << " =";
            bool first = true;
            for (const auto binding : getBindings(id)) {
                const auto& table = bindingTypes[static_cast<size_t>(binding.type)];
                file << (first ? " " : ", ") << table.prefix << table.names[binding.code];
                first = false;
            }
            file << '\n';
        }
        file << '\n';
    }
    file.close();
    if (!file) {
        LUG_LOG.error("ActionMap: cannot save {}", filename);
        return false;
    }
    return true;
}

} // Input
} // Core
} // lug
