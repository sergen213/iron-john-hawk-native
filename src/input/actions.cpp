#include "input/actions.h"
#include "input/controls.h"
#include "input/keys.h"
#include <algorithm>

namespace ijh::input {
namespace {
struct More { unsigned places; int code; };
struct Table { std::vector<ActionInfo> info; std::vector<More> more; };
const Table& table() {
    static const Table t = [] {
        Table t;
        using Names = std::vector<std::string>;
        const auto add = [&](const char* id, const char* label, unsigned where, int code, Names keys, Names buttons) {
            t.info.push_back({id, label, std::move(keys), std::move(buttons)});
            t.more.push_back({where, code});
        };
        constexpr unsigned both = kLevel | kInventory;
        add("forward", "Walk forward", kLevel, 0x11, {"W", "Up", "Mouse Right"}, {"-lefty", "dpup"});
        add("back", "Walk backward", kLevel, 0x1f, {"S", "Down"}, {"+lefty", "dpdown"});
        add("turn_left", "Turn left", kLevel, 0xcb, {"Left"}, {"-leftx", "dpleft", "-rightx"});
        add("turn_right", "Turn right", kLevel, 0xcd, {"Right"}, {"+leftx", "dpright", "+rightx"});
        add("roll_left", "Roll to the left", kLevel, 0x1e, {"A", "End"}, {"leftshoulder"});
        add("roll_right", "Roll to the right", kLevel, 0x20, {"D", "PageDown"}, {"rightshoulder"});
        add("run", "Run (hold)", kLevel, 0x2a, {"Left Shift", "Right Shift"}, {"lefttrigger"});
        add("always_run", "Always run on or off", kLevel, 0x3a, {"CapsLock"}, {"leftstick"});
        add("shoot", "Shoot", kLevel, 0x1d, {"Left Ctrl", "Right Ctrl", "Insert", "Mouse Left"}, {"righttrigger"});
        add("jump", "Jump, continue", kLevel, 0x39, {"Space", "PageUp"}, {"a"});
        add("look", "Look around (hold and move)", kLevel, 0x26, {"L"}, {"rightstick"});
        add("quick_items", "Quick items (hold and press the D-pad)", kLevel, -1, {}, {"x"});
        add("quick1", "Quick item 1", kLevel, 0x3b, {"F1"}, {});
        add("quick2", "Quick item 2", kLevel, 0x3c, {"F2"}, {});
        add("quick3", "Quick item 3", kLevel, 0x3d, {"F3"}, {});
        add("quick4", "Quick item 4", kLevel, 0x3e, {"F4"}, {});
        add("inventory", "Inventory", both, 0x17, {"I"}, {"y"});
        add("menu", "Menu, back", both, 0x01, {"Escape"}, {"start"});
        add("help", "Help", both, 0x23, {"H"}, {"back"});
        add("item_left", "Inventory: item to the left", kInventory, 0xcb, {"Left"}, {"-leftx", "dpleft"});
        add("item_right", "Inventory: item to the right", kInventory, 0xcd, {"Right"}, {"+leftx", "dpright"});
        add("item_use", "Inventory: use", kInventory, 0x16, {"U"}, {"a"});
        add("item_equip", "Inventory: equip", kInventory, 0x12, {"E", "Up", "Down"}, {"x", "dpup", "dpdown"});
        add("item_discard", "Inventory: discard", kInventory, 0x20, {"D"}, {"leftstick"});
        add("inventory_close", "Inventory: close", kInventory, 0x01, {}, {"b"});
        add("inventory_load", "Inventory: load a game", kInventory, 0x26, {"L"}, {"leftshoulder"});
        add("inventory_save", "Inventory: save the game", kInventory, 0x1f, {"S"}, {"rightshoulder"});
        add("inventory_options", "Inventory: options", kInventory, 0x18, {"O"}, {"lefttrigger"});
        add("inventory_quit", "Inventory: end the game", kInventory, 0x10, {"Q"}, {});
        return t;
    }();
    return t;
}
const More* more(std::string_view action) {
    const auto& t = table();
    const auto i = std::ranges::find(t.info, action, &ActionInfo::id);
    return i == t.info.end() ? nullptr : &t.more[size_t(i - t.info.begin())];
}
// One number for one key or button, however it is spelled; -1 for names nobody knows.
int number(std::string_view name, bool button) { return (button ? control_from_name(name) : press_from_name(name)).value_or(-1); }
} // namespace

std::span<const ActionInfo> actions() { return table().info; }
unsigned places(std::string_view action) { const auto* m = more(action); return m ? m->places : 0; }
int code_of(std::string_view action) { const auto* m = more(action); return m ? m->code : -1; }

std::vector<std::string> split_names(std::string_view joined) {
    std::vector<std::string> out;
    for (size_t at = 0; at < joined.size();) {
        const size_t end = std::min(joined.find('|', at), joined.size());
        if (end > at) out.emplace_back(joined.substr(at, end - at));
        at = end + 1;
    }
    return out;
}
std::vector<std::string> names_of(const std::map<std::string, std::string>& settings, const ActionInfo& a, bool buttons) {
    const auto own = settings.find(a.id);
    return own != settings.end() ? split_names(own->second) : buttons ? a.default_buttons : a.default_keys;
}
bool valid_name(std::string_view name, bool button) { return number(name, button) >= 0; }

std::vector<Conflict> conflicts(const Settings& s) {
    struct Use { int number; std::string name; const ActionInfo* action; unsigned places; };
    std::vector<Conflict> out;
    for (const bool button : {false, true}) {
        std::vector<Use> uses;
        for (const auto& a : actions())
            for (auto& name : names_of(button ? s.buttons : s.keys, a, button)) {
                const int n = number(name, button);
                if (n < 0) continue;
                const unsigned where = places(a.id);
                for (const auto& u : uses) if (u.number == n && u.action != &a && (u.places & where)) out.push_back({name, button, u.action, &a});
                uses.push_back({n, std::move(name), &a, where});
            }
    }
    return out;
}
} // namespace ijh::input
