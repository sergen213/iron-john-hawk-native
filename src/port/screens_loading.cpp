// What is shown while a level is loaded: its picture with a bar, or ten pictures in turn if nobody knows how much there is to load.
#include "port/screens.h"
#include "port/script_engine.h"
#include <algorithm>
#include <array>
#include <cstdio>

namespace ijh::port::screen {
using namespace guest;
namespace {
constexpr uint32_t kUnknownSize = 0x1400000;
constexpr uint16_t kPictures = 10;
constexpr int kBarX = 17, kBarY = 33, kBarWidth = 118, kBarHeight = 13, kTextY = 34, kTextFont = 1;
constexpr addr kBackground = 0x5123b8, kPanel = 0x51242c, kSpace = 0x468e09;
constexpr addr kLock = 0x42d17c, kUnlock = 0x42ee94, kShow = 0x42e77c, kRepeat = 0x42ece4, kLoadPicture = 0x42f5b0, kFindSize = 0x42c008;
uint32_t& size() { return ref<uint32_t>(0x512408); }               // bytes to load
int32_t& panel_x() { return ref<int32_t>(0x5123f8); }              // from the level's description
int32_t& panel_y() { return ref<int32_t>(0x5123fc); }
bool has_background() { return ref<addr>(0x5123e4); }
uint16_t& next_picture() { return ref<uint16_t>(0x51246a); }
uint32_t& is_shown() { return ref<uint32_t>(0x446f10); }
addr picture(int n) { return 0x50e920 + addr(n) * addr(sizeof(Surface)); }

void draw_panel(uint32_t loaded, uint32_t all) { // [0x42b810]
    if (!engine::call(kLock)) return;
    const int x = panel_x(), y = panel_y(), bar = all ? int(std::min<uint32_t>(kBarWidth * loaded / all, kBarWidth)) : kBarWidth;
    if (has_background()) engine::draw_picture(0, 0, kBackground);
    engine::draw_picture(x, y, kPanel);
    engine::draw_box(int16_t(x + kBarX), int16_t(y + kBarY), kBarWidth, kBarHeight, engine::color(7, 7, 7));
    engine::draw_box(int16_t(x + kBarX), int16_t(y + kBarY), bar, kBarHeight, engine::color(10, 10, 31));
    engine::call(kShow);
    engine::call(kUnlock);
}
void draw_next_picture() {
    if (engine::call(kLock)) {
        const Surface& first = ref<Surface>(picture(0));
        engine::draw_picture(int(uint32_t(canvas().w - int(first.w)) >> 1), int(uint32_t(canvas().h - int(first.h)) >> 1), picture(next_picture()));
        engine::call(kShow);
        engine::call(kUnlock);
    }
    if (++next_picture() >= kPictures) next_picture() = 0;
}
void show_progress() {
    if (!is_shown()) return;
    if (size() == kUnknownSize) draw_next_picture();
    else draw_panel(uint32_t(resource::read_so_far(0)), size());
}
void wait_for_space() {                   // when everything is loaded. Not for a program that is to end after one step
    if (ref<uint32_t>(0x4445d4) || !has_background()) return;
    const auto full = [] { draw_panel(size() + 100, size()); };
    const auto wait = [](bool down) { while ((ref<uint8_t>(kSpace) != 0) != down) engine::call(0x40add4); };
    full(); full();                       // both pictures of the screen
    const engine::Shared<std::array<char, 24>> text(std::to_array("Press Space to Continue"));
    engine::draw_text(int16_t(panel_x() + kBarX), int16_t(panel_y() + kTextY), text.at(), engine::font(kTextFont));
    engine::call(kShow);
    wait(true);
    full();
    wait(false);
    engine::call(kRepeat);
}
void load_pictures() { // [0x42b960]
    const engine::Shared<std::array<char, 32>> name;
    const auto load = [&](addr to) { engine::call(kLoadPicture, {.eax = name.at(), .edx = to}); };
    if (size() == kUnknownSize) {
        next_picture() = 0;
        for (int n = 0; n < kPictures; ++n) { std::snprintf(name->data(), name->size(), "misc\\load%04d.tga", n + 1); load(picture(n)); }
        return;
    }
    if (panel_x() < 1 || panel_x() > 629) panel_x() = 262;
    if (panel_y() < 1 || panel_y() > 399) panel_y() = 203;
    std::snprintf(name->data(), name->size(), "MISC\\LOADSCRN.TGA");
    load(kPanel);
}
void begin_loading() {
    engine::call(kFindSize);
    const auto clear = [] { engine::draw_box(0, 0, int16_t(canvas().w), int16_t(canvas().h), engine::color(0, 0, 0)); };
    engine::call(kLock);
    clear();
    engine::call(kShow);
    clear();
    engine::call(kUnlock);
    ref<uint16_t>(0x512468) = 0;
    next_picture() = 0;
    load_pictures();
    is_shown() = 1;
}

void vary(std::mt19937& r, Regs&) {
    size() = r() % 3 ? 1 + r() % 5000000 : r() % 2 ? kUnknownSize : 0;
    panel_x() = 1 + int(r() % 700); panel_y() = 1 + int(r() % 450);
    ref<addr>(0x5123e4) = r() % 3; is_shown() = r() % 4; next_picture() = uint16_t(r() % kPictures);
    ref<uint32_t>(0x4468c4) = r() % 3000000; ref<uint32_t>(0x4468c8) = r() % 3000000;   // read so far
    ref<uint32_t>(picture(0) + 4) = r() % 700; ref<uint32_t>(picture(0) + 8) = r() % 450;
    ref<uint32_t>(0x4445d4) = r() % 5 == 0;
}
void on_progress(Call&) { show_progress(); }
void on_wait(Call&) { wait_for_space(); }
void on_begin(Call&) { begin_loading(); }

// Goes with them: 0x42b810 0x42b960
constexpr Function kFunctions[] = {
    {.where = 0x42ba4c, .name = "show how much is loaded", .run = on_progress, .prologue = 10, .result = 0, .prove = proof<0x42ba4c, on_progress, 0, vary>},
    {.where = 0x42bb8c, .name = "wait after loading", .run = on_wait, .prologue = 8, .result = 0, .prove = proof<0x42bb8c, on_wait, 0, vary>},
    {.where = 0x42bdc0, .name = "begin to show the loading", .run = on_begin, .prologue = 8, .result = 0, .prove = proof<0x42bdc0, on_begin, 0, vary>},
};
} // namespace
std::span<const Function> loading_functions() { return kFunctions; }
} // namespace ijh::port::screen
