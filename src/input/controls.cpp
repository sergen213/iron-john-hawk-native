#include "input/controls.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace ijh::input {
std::optional<int> control_from_name(std::string_view name) {
    const bool negative = name.starts_with('-');
    const std::string bare(negative || name.starts_with('+') ? name.substr(1) : name);
    if (const auto a = SDL_GetGamepadAxisFromString(bare.c_str()); a != SDL_GAMEPAD_AXIS_INVALID) {
        const bool trigger = a == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || a == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
        if (trigger ? negative : bare.size() == name.size()) return std::nullopt; // half a stick needs its direction
        return axis_control(a, negative);
    }
    if (bare.size() != name.size()) return std::nullopt;
    const auto b = SDL_GetGamepadButtonFromString(bare.c_str());
    return b == SDL_GAMEPAD_BUTTON_INVALID ? std::nullopt : std::optional<int>(b);
}

Family family_of(SDL_Gamepad* pad) {
    if (SDL_GetGamepadVendor(pad) == 0x28de && SDL_GetGamepadProduct(pad) == 0x1205) return Family::SteamDeck;
    switch (SDL_GetGamepadType(pad)) {
    case SDL_GAMEPAD_TYPE_PS3: case SDL_GAMEPAD_TYPE_PS4: case SDL_GAMEPAD_TYPE_PS5: return Family::PlayStation;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return Family::Switch;
    default: return Family::Xbox;
    }
}
const char* family_name(Family f) {
    switch (f) {
    case Family::PlayStation: return "PlayStation";
    case Family::Switch: return "Nintendo Switch";
    case Family::SteamDeck: return "Steam Deck";
    case Family::Xbox: break;
    }
    return "Xbox";
}
std::string control_text(std::string_view name, Family f) {
    struct Row { std::string_view name; const char* text[4]; }; // in the order of Family
    static constexpr Row rows[] = {
        {"a", {"A", "✕", "B", "A"}}, {"b", {"B", "○", "A", "B"}}, {"x", {"X", "□", "Y", "X"}}, {"y", {"Y", "△", "X", "Y"}}, // by position
        {"leftshoulder", {"LB", "L1", "L", "L1"}}, {"rightshoulder", {"RB", "R1", "R", "R1"}},
        {"lefttrigger", {"LT", "L2", "ZL", "L2"}}, {"righttrigger", {"RT", "R2", "ZR", "R2"}},
        {"leftstick", {"LS", "L3", "left stick", "L3"}}, {"rightstick", {"RS", "R3", "right stick", "R3"}},
        {"back", {"View", "Create", "−", "View"}}, {"start", {"Menu", "Options", "+", "Menu"}}, {"guide", {"Xbox", "PS", "Home", "Steam"}},
        {"paddle1", {"P1", "RB paddle", "right SR", "R4"}}, {"paddle2", {"P3", "LB paddle", "left SL", "L4"}}, {"paddle3", {"P2", "right Fn", "right SL", "R5"}}, {"paddle4", {"P4", "left Fn", "left SR", "L5"}},
        {"dpup", {"D-pad up", "D-pad up", "D-pad up", "D-pad up"}}, {"dpdown", {"D-pad down", "D-pad down", "D-pad down", "D-pad down"}},
        {"dpleft", {"D-pad left", "D-pad left", "D-pad left", "D-pad left"}}, {"dpright", {"D-pad right", "D-pad right", "D-pad right", "D-pad right"}},
    };
    if (name == "+lefttrigger" || name == "+righttrigger") name.remove_prefix(1);
    if (const auto r = std::ranges::find(rows, name, &Row::name); r != std::end(rows)) return r->text[size_t(f)];
    if (name.size() == 6 || name.size() == 7) {
        const std::string_view side = name.substr(1, name.size() - 2);
        if ((side == "left" || side == "right") && (name[0] == '-' || name[0] == '+'))
            return std::string(side) + " stick " + (name.back() == 'x' ? (name[0] == '-' ? "left" : "right") : (name[0] == '-' ? "up" : "down"));
    }
    return std::string(name);
}

Stick shape_stick(Stick raw, int dead_zone_percent, double curve) {
    const double size = std::hypot(raw.x, raw.y), dead = std::clamp(dead_zone_percent, 0, 99) / 100.0;
    if (size <= dead || size <= 0) return {};
    const double out = std::pow(std::min(1.0, (size - dead) / (1 - dead)), curve);
    return {raw.x / size * out, raw.y / size * out};
}
Stick snap_to_eight(Stick s) {
    const double size = std::hypot(s.x, s.y);
    if (size <= 0) return {};
    const int k = int(std::lround(std::atan2(s.y, s.x) / (std::numbers::pi / 4))) & 7; // 0 right, 2 down, 4 left, 6 up
    static constexpr int x[] = {1, 1, 0, -1, -1, -1, 0, 1}, y[] = {0, 1, 1, 1, 0, -1, -1, -1};
    return {x[k] * size, y[k] * size};
}
void put_sticks(PadState& p, Stick left, Stick right, const StickSettings& s) {
    left = shape_stick(left, s.dead_zone, s.curve);
    right = shape_stick(right, s.dead_zone, s.curve);
    if (s.snap) left = snap_to_eight(left);
    const auto put = [&](SDL_GamepadAxis a, double v) { p[size_t(axis_control(a, false))] = std::max(0.0, v); p[size_t(axis_control(a, true))] = std::max(0.0, -v); };
    put(SDL_GAMEPAD_AXIS_LEFTX, left.x); put(SDL_GAMEPAD_AXIS_LEFTY, left.y);
    put(SDL_GAMEPAD_AXIS_RIGHTX, right.x); put(SDL_GAMEPAD_AXIS_RIGHTY, right.y);
}
} // namespace ijh::input
