// A wider view. The program takes its picture size from a table of video modes, and tiles, clipping and text follow it.
// Its scripts read the position and the size of the view as well: only what is on the screen can be aimed at, creatures
// appear outside of it, and scenes wait until the camera has arrived. So there are two cameras. The program's own, 640 pixels
// wide, is the one the game goes by; the same with every width. While a picture is drawn a wider one around the same middle
// takes its place, moved where that is needed to stay inside of the map.
#include "game/game.h"
#include "port/data.h"
#include "port/levels_moments.h"
#include "runtime/guest.h"
#include <algorithm>
#include <cstring>
#include <string>
#include <utility>

namespace ijh::game {
using namespace guest;
namespace {
constexpr addr kWidth = 0x447050, kHalfWidth = 0x5123ec, kCameraX = 0x512428, kCameraY = 0x512424;
int g_wide = 640;
addr g_camera = 0, g_lock = 0, g_game_width = 0;            // the last one: the width that scripts and sounds see
struct { int32_t x, y; } g_own, g_shown;                    // the program's camera while the wide one is in its place, and that one
bool g_drawing = false;

void set_game_width(int w) { port::g_game_width = ref<int32_t>(g_game_width) = w; }   // for native and for original code
void set_width(int w) { ref<int32_t>(kWidth) = w; ref<int32_t>(kHalfWidth) = w / 2; }
// void 0x42a910(): follows the hero, or stays where a script has put the camera; keeps inside of the map
void on_camera(Call& c) {
    const Regs in = c.r;
    set_width(640);
    call_with(g_camera, c.r);
    set_width(g_wide);
    if (port::level::moment(in.eip) != port::level::Moment::ViewFollows) return; // a script asks; the level loop draws
    g_own = {ref<int32_t>(kCameraX), ref<int32_t>(kCameraY)};
    ref<int32_t>(kCameraX) = g_own.x - (g_wide - 640) / 2;
    c.r = in;
    c.r.eax = call_with(g_camera, c.r);
    g_shown = {ref<int32_t>(kCameraX), ref<int32_t>(kCameraY)};
    set_game_width(g_wide);                                 // scripts draw the display now
    g_drawing = true;
}
// void* 0x42ee94(): locks the surface; the call after the picture has been shown ends the drawing
void on_lock(Call& c) {
    if (port::level::moment(c.r.eip) == port::level::Moment::PictureDone && std::exchange(g_drawing, false)) {
        // A value that a script has set meanwhile stays (ROACH.X jumps to the end of a scene like that).
        if (ref<int32_t>(kCameraX) == g_shown.x) ref<int32_t>(kCameraX) = g_own.x;
        if (ref<int32_t>(kCameraY) == g_shown.y) ref<int32_t>(kCameraY) = g_own.y;
        set_game_width(640);
    }
    c.r.eax = call_with(g_lock, c.r);
}
} // namespace

void install_view(int width) {
    if (width == 640) return;
    g_wide = width;
    ref<int32_t>(0x4470b4) = width;                              // mode 0, 640x400
    g_game_width = alloc(4);
    set_game_width(640);
    g_camera = hook(0x42a910, "camera", &on_camera, 0, 6);
    g_lock = hook(0x42ee94, "lock picture", &on_lock, 0, 5);
    if (g_widen_original) g_widen_original(width, g_game_width);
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
