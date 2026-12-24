#include "input/keys.h"
#include <SDL3/SDL_keyboard.h>
#include <algorithm>
#include <array>
#include <iterator>
#include <string>

namespace ijh::input {
namespace {
constexpr auto kTable = [] {
    std::array<uint8_t, 256> t{};
    constexpr uint8_t letters[] = {0x1e, 0x30, 0x2e, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32, 0x31, 0x18, 0x19, 0x10, 0x13, 0x1f, 0x14, 0x16, 0x2f, 0x11, 0x2d, 0x15, 0x2c};
    for (size_t i = 0; i < 26; ++i) t[SDL_SCANCODE_A + i] = letters[i];
    for (size_t i = 0; i < 10; ++i) { t[SDL_SCANCODE_1 + i] = uint8_t(2 + i); t[SDL_SCANCODE_F1 + i] = uint8_t(0x3b + i); }
    t[SDL_SCANCODE_F11] = 0x57; t[SDL_SCANCODE_F12] = 0x58;
    t[SDL_SCANCODE_RETURN] = 0x1c; t[SDL_SCANCODE_ESCAPE] = 1; t[SDL_SCANCODE_BACKSPACE] = 0x0e; t[SDL_SCANCODE_TAB] = 0x0f; t[SDL_SCANCODE_SPACE] = 0x39;
    t[SDL_SCANCODE_MINUS] = 0x0c; t[SDL_SCANCODE_EQUALS] = 0x0d; t[SDL_SCANCODE_LEFTBRACKET] = 0x1a; t[SDL_SCANCODE_RIGHTBRACKET] = 0x1b;
    t[SDL_SCANCODE_BACKSLASH] = 0x2b; t[SDL_SCANCODE_NONUSHASH] = 0x2b; t[SDL_SCANCODE_NONUSBACKSLASH] = 0x56; t[SDL_SCANCODE_SEMICOLON] = 0x27;
    t[SDL_SCANCODE_APOSTROPHE] = 0x28; t[SDL_SCANCODE_GRAVE] = 0x29; t[SDL_SCANCODE_COMMA] = 0x33; t[SDL_SCANCODE_PERIOD] = 0x34; t[SDL_SCANCODE_SLASH] = 0x35;
    t[SDL_SCANCODE_CAPSLOCK] = 0x3a; t[SDL_SCANCODE_SCROLLLOCK] = 0x46; t[SDL_SCANCODE_NUMLOCKCLEAR] = 0x45;
    t[SDL_SCANCODE_LCTRL] = 0x1d; t[SDL_SCANCODE_LSHIFT] = 0x2a; t[SDL_SCANCODE_LALT] = 0x38; t[SDL_SCANCODE_RSHIFT] = 0x36;
    t[SDL_SCANCODE_RCTRL] = 0x9d; t[SDL_SCANCODE_RALT] = 0xb8;
    t[SDL_SCANCODE_HOME] = 0xc7; t[SDL_SCANCODE_UP] = 0xc8; t[SDL_SCANCODE_PAGEUP] = 0xc9; t[SDL_SCANCODE_LEFT] = 0xcb; t[SDL_SCANCODE_RIGHT] = 0xcd;
    t[SDL_SCANCODE_END] = 0xcf; t[SDL_SCANCODE_DOWN] = 0xd0; t[SDL_SCANCODE_PAGEDOWN] = 0xd1; t[SDL_SCANCODE_INSERT] = 0xd2; t[SDL_SCANCODE_DELETE] = 0xd3;
    t[SDL_SCANCODE_KP_7] = 0x47; t[SDL_SCANCODE_KP_8] = 0x48; t[SDL_SCANCODE_KP_9] = 0x49; t[SDL_SCANCODE_KP_MINUS] = 0x4a; t[SDL_SCANCODE_KP_4] = 0x4b;
    t[SDL_SCANCODE_KP_5] = 0x4c; t[SDL_SCANCODE_KP_6] = 0x4d; t[SDL_SCANCODE_KP_PLUS] = 0x4e; t[SDL_SCANCODE_KP_1] = 0x4f; t[SDL_SCANCODE_KP_2] = 0x50;
    t[SDL_SCANCODE_KP_3] = 0x51; t[SDL_SCANCODE_KP_0] = 0x52; t[SDL_SCANCODE_KP_PERIOD] = 0x53; t[SDL_SCANCODE_KP_MULTIPLY] = 0x37;
    t[SDL_SCANCODE_KP_DIVIDE] = 0xb5; t[SDL_SCANCODE_KP_ENTER] = 0x9c;
    return t;
}();
} // namespace

std::optional<uint32_t> to_dik(SDL_Scancode s) {
    if (s <= SDL_SCANCODE_UNKNOWN || size_t(s) >= kTable.size() || !kTable[size_t(s)]) return std::nullopt;
    return kTable[size_t(s)];
}
std::optional<uint32_t> dik_from_name(std::string_view n) {
    if (n == "Ctrl") n = "Left Ctrl"; else if (n == "Alt") n = "Left Alt"; else if (n == "Shift") n = "Left Shift"; else if (n == "Enter") n = "Return";
    return to_dik(SDL_GetScancodeFromName(std::string(n).c_str()));
}

std::optional<int> press_from_name(std::string_view n) {
    static constexpr std::string_view names[] = {"Mouse Left", "Mouse Right", "Mouse Middle", "Mouse 4", "Mouse 5", "Wheel Up", "Wheel Down"};
    static_assert(std::size(names) == kPressCount - kMouseLeft);
    if (const auto i = std::ranges::find(names, n); i != std::end(names)) return kMouseLeft + int(i - names);
    const SDL_Scancode s = SDL_GetScancodeFromName(std::string(n).c_str());
    return s == SDL_SCANCODE_UNKNOWN ? std::nullopt : std::optional<int>(s);
}
std::optional<Code> original_code(int press) {
    if (press >= kMouseLeft) return press <= kMouseMiddle ? std::optional<Code>(kButtonLeft + press - kMouseLeft) : std::nullopt;
    return to_dik(SDL_Scancode(press));
}
} // namespace ijh::input
