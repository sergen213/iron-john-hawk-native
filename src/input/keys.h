#pragma once
// Keys and mouse buttons: SDL's names, the codes DirectInput gives them, and one numbering for both.
#include <SDL3/SDL_scancode.h>
#include <cstdint>
#include <optional>
#include <string_view>

namespace ijh::input {
// DirectInput code of a key: the scan code of the PC keyboard, plus 0x80 for the keys that send a prefix. By position,
// like the original.
std::optional<uint32_t> to_dik(SDL_Scancode);
std::optional<uint32_t> dik_from_name(std::string_view sdl_name);

// Something the user presses: a scan code, or one of these.
enum Press : int { kMouseLeft = SDL_SCANCODE_COUNT, kMouseRight, kMouseMiddle, kMouse4, kMouse5, kWheelUp, kWheelDown, kPressCount };
std::optional<int> press_from_name(std::string_view name); // SDL's key names, "Mouse Left", "Wheel Up", ...

// Something the program sees pressed: a DirectInput code below 256, or a mouse button.
using Code = int;
constexpr Code kButtonLeft = 256, kButtonRight = 257, kButtonMiddle = 258, kCodeCount = 259;
std::optional<Code> original_code(int press);              // what the press means without any assignment
} // namespace ijh::input
