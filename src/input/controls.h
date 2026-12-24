#pragma once
// The controls of a gamepad under one numbering, their names, and what is done to the sticks.
#include <SDL3/SDL_gamepad.h>
#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace ijh::input {
// Buttons first, then every axis twice: its positive half and its negative one.
constexpr int kControlCount = SDL_GAMEPAD_BUTTON_COUNT + 2 * SDL_GAMEPAD_AXIS_COUNT;
constexpr int axis_control(SDL_GamepadAxis a, bool negative) { return SDL_GAMEPAD_BUTTON_COUNT + 2 * int(a) + negative; }
std::optional<int> control_from_name(std::string_view); // "a", "dpup", "-leftx", "righttrigger" or "+righttrigger"
constexpr bool is_stick(int control) { return control >= SDL_GAMEPAD_BUTTON_COUNT && control < axis_control(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, false); }
constexpr bool is_dpad(int control) { return control >= SDL_GAMEPAD_BUTTON_DPAD_UP && control <= SDL_GAMEPAD_BUTTON_DPAD_RIGHT; }

enum class Family { Xbox, PlayStation, Switch, SteamDeck };
Family family_of(SDL_Gamepad*);
const char* family_name(Family);
std::string control_text(std::string_view name, Family); // what is printed on it: "A", "✕", "ZR", "L4", "left stick up"

struct Stick { double x = 0, y = 0; };                   // -1 to 1, y down
Stick shape_stick(Stick raw, int dead_zone_percent, double curve); // round dead zone; what is left of the way is 0 to 1 again
Stick snap_to_eight(Stick);                              // a diagonal counts fully in both directions, like two keys

using PadState = std::array<double, kControlCount>;      // 0 to 1
struct StickSettings { int dead_zone = 20; double curve = 1; bool snap = true; };
void put_sticks(PadState&, Stick left_raw, Stick right_raw, const StickSettings&);
} // namespace ijh::input
