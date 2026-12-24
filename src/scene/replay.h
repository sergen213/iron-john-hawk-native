#pragma once
#include "scene/scene.h"

namespace ijh::scene {
// Draws tiles and sprites the way the program does, in RGB565, for comparison. pixels: width * height.
void replay(const Scene&, std::vector<uint16_t>& pixels);
uint16_t to_565(uint32_t rgba, const std::array<uint8_t, 3>& light, bool five_bits);
} // namespace ijh::scene
