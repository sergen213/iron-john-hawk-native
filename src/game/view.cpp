// A wider view. The program takes its picture size from a table of video modes and everything in the level follows it: the
// tiles, the camera's limits, clipping, the display. These are the few places that count on 640 pixels all the same.
#include "game/game.h"
#include "runtime/guest.h"
#include <algorithm>
#include <array>
#include <cstring>

namespace ijh::game {
using namespace guest;
namespace {
void set_operand(addr instruction, uint8_t opcode, uint32_t before, uint32_t after) { // mov r32, imm32
    std::array<uint8_t, 5> old{opcode}, now{opcode};
    std::memcpy(&old[1], &before, 4); std::memcpy(&now[1], &after, 4);
    patch(instruction, old, now);
}
} // namespace

void install_view(int width) {
    if (width == 640) return;
    ref<int32_t>(0x4470b4) = width;                              // mode 0, 640x400
    set_operand(0x42b1ab, 0xbb, 1280, uint32_t(width) * 2);      // bytes of the last row, which is made black
    set_operand(0x4227bc, 0xb9, 640, uint32_t(width));           // centred text
    set_operand(0x4228f0, 0xba, 640, uint32_t(width));
    set_operand(0x423137, 0xb8, 640, uint32_t(width));           // size of a copy of the screen when the script names none
}
int view_width(Aspect a, int window_w, int window_h) {
    double ratio = 1.6;
    switch (a) {
    case Aspect::Original: return 640;
    case Aspect::Wide16x9: ratio = 16.0 / 9; break;
    case Aspect::Wide21x9: ratio = 64.0 / 27; break;             // what is sold as 21:9
    case Aspect::Wide32x9: ratio = 32.0 / 9; break;
    case Aspect::Auto: if (window_w > 0 && window_h > 0) ratio = double(window_w) / window_h; break;
    }
    return std::clamp(int(400 * ratio / 8 + 0.5) * 8, 640, 1424);
}
} // namespace ijh::game
