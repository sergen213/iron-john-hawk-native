// A wider view in the original's own code; see src/game/view.cpp. Our functions ask for the width instead.
#include "reference/program.h"
#include "reference/runtime/program.h"
#include <array>
#include <cstring>

namespace ijh::reference {
using namespace guest;
namespace {
addr g_game_width = 0;                                       // where the width is that scripts and sounds see
void set_operand(addr instruction, uint8_t opcode, uint32_t before, uint32_t after) { // mov r32, imm32
    std::array<uint8_t, 5> old{opcode}, now{opcode};
    std::memcpy(&old[1], &before, 4); std::memcpy(&now[1], &after, 4);
    patch(instruction, old, now);
}
void limit_pointer(addr instruction, addr width) {          // mov bx, [0x447050]
    const std::array<uint8_t, 7> old{0x66, 0x8b, 0x1d, 0x50, 0x70, 0x44, 0x00};
    std::array<uint8_t, 7> now{0x66, 0x8b, 0x1d};
    std::memcpy(&now[3], &width, 4);
    patch(instruction, old, now);
}
void read_game_width(addr instruction) {                    // mov eax, [0x447050]
    const std::array<uint8_t, 5> old{0xa1, 0x50, 0x70, 0x44, 0x00};
    std::array<uint8_t, 5> now{0xa1};
    std::memcpy(&now[1], &g_game_width, 4);
    patch(instruction, old, now);
}
} // namespace
void widen_original(int width, addr game_width) {                             // in its code; our functions ask for the width
    g_game_width = game_width;
    // The mask painter takes the width of the screen for that of a tile (0x401ee5); the original has both at 640.
    const addr tile_pitch = alloc(4);
    ref<uint32_t>(tile_pitch) = 1280;
    std::array<uint8_t, 7> before{0x0f, 0xaf, 0x05, 0x48, 0x70, 0x44, 0x00}, after = before;
    std::memcpy(&after[3], &tile_pitch, 4);
    patch(0x401ee5, before, after);
    read_game_width(0x41c648);                                   // the script variable ScrWidth
    for (const addr a : {0x411013u, 0x423a7fu, 0x423e14u}) read_game_width(a); // where sounds are heard from
    const addr page_width = alloc(4);                            // all pages with a pointer are this wide
    ref<int32_t>(page_width) = 640;
    for (const addr a : {0x40345cu, 0x4087a4u, 0x408962u, 0x408ad7u}) limit_pointer(a, page_width);
    set_operand(0x42b1ab, 0xbb, 1280, uint32_t(width) * 2);      // bytes of the last row, which is made black
    set_operand(0x4227bc, 0xb9, 640, uint32_t(width));           // centred text
    set_operand(0x4228f0, 0xba, 640, uint32_t(width));
    set_operand(0x423137, 0xb8, 640, uint32_t(width));           // size of a copy of the screen when the script names none
}
} // namespace ijh::reference
