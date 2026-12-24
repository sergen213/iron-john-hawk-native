// A wider view. The program takes its picture size from a table of video modes and everything in the level follows it: the
// tiles, the camera's limits, clipping, the display. These are the few places that count on 640 pixels all the same.
#include "game/game.h"
#include "runtime/guest.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <string>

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
std::string level_file(int id) {
    static constexpr struct { int id; const char* folder; } levels[] = {
        {101, "1BEACH\\BEACH"}, {102, "1BEACH\\CAVEPOS"}, {103, "1BEACH\\SHIP"}, {104, "1BEACH\\BKBEACH"}, {201, "2CLIFF\\CLIFF"},
        {301, "3DESERT\\DESERT"}, {302, "3DESERT\\SUBWORLD"}, {303, "3DESERT\\SCRPTMPL"}, {304, "3DESERT\\WRATHPK"},
        {401, "4JUNGLE\\JUNGLE"}, {402, "4JUNGLE\\BURIAL"}, {403, "4JUNGLE\\SWAMP"}, {501, "5TEMPLE\\LTEMPLE"}, {502, "5TEMPLE\\TRAP"},
        {601, "6NAZI\\FACTORY"}, {602, "6NAZI\\LAB"}, {603, "6NAZI\\BRIDGE"}, {604, "6NAZI\\ARCHIVE"}, {701, "7DIABLO\\MTDIABLO"},
        {801, "8KEEP\\KEEP1"}, {802, "8KEEP\\KEEP2"}, {803, "8KEEP\\EBEACH"}};
    for (const auto& l : levels) if (l.id == id) return std::string("LEVELS\\") + l.folder + "\\LEVEL.TXT";
    return {};
}
} // namespace ijh::game
