#pragma once
#include <SDL3/SDL_scancode.h>
#include <cstdint>
#include <optional>
#include <string_view>

namespace ijh::app {
// DirectInput code of a key: the scan code of the PC keyboard, plus 0x80 for the keys that send a prefix. By position,
// like the original.
std::optional<uint32_t> to_dik(SDL_Scancode);
std::optional<uint32_t> dik_from_name(std::string_view sdl_name);
} // namespace ijh::app
