#include "input/game_view.h"
#include "runtime/guest.h"
#include "win32/host.h"
#include <atomic>
#include <cstring>

namespace ijh::input {
using namespace guest;
namespace {
// The dialogs (0x40940c) work on an array of entries, each beginning with its kind; the marked entry has a global.
constexpr addr kDialogs = 0x445ff0, kMarked = 0x445ffc, kTyping = 0x445fec;
constexpr uint32_t kEntrySize = 0x19d, kText = 0xd1;
constexpr addr kPointers = 0x4467fc;                        // how many screens with a pointer are open
constexpr addr kKeys = 0x468dd0;                            // one byte per scan code: 1 the key, 2 its twin with a prefix
constexpr addr kMouseButtons = 0x4693c2;
constexpr addr kHero = 0x47d6e8, kLocals = kHero + 0xd4;    // object 0 and its variables, 16 bits each
constexpr addr kGlobals = 0x50d9e0;                         // variables shared by all scripts, 16 bits each
std::atomic<uint32_t> g_dialog{0};
std::atomic<bool> g_installed{false};
addr g_run_dialog = 0;

int local(int n) { return ref<int16_t>(kLocals + uint32_t(n) * 2); }
int global(int n) { return ref<int16_t>(kGlobals + uint32_t(n) * 2); }
void on_dialog(Call& c) { g_dialog = c.r.eax; c.r.eax = call_with(g_run_dialog, c.r); }
} // namespace

void install_probe() {
    g_run_dialog = hook(0x40940c, "run dialog", &on_dialog, 0, 6);
    g_installed = true;
}
GameView look_at_game() {
    GameView v;
    if (!g_installed || !win32::window_ready() || has_exited()) return v;
    if (win32::film_playing()) { v.screen = Screen::Page; return v; }
    if (const addr dialog = g_dialog; ref<int32_t>(kDialogs) > 0 && dialog) {
        v.screen = Screen::Dialog;
        v.entry = ref<int32_t>(kMarked);
        v.typing = ref<int32_t>(kTyping) != 0;
        if (v.entry < 0 || v.entry > 16) { v.entry = 0; return v; }
        const addr entry = dialog + uint32_t(v.entry) * kEntrySize;
        const uint8_t kind = ref<uint8_t>(entry);
        v.widget = kind >= 1 && kind <= 4 ? Widget(kind) : Widget::Other;
        if (v.widget == Widget::Text) v.text_length = int(strnlen(ptr<char>(entry + kText), 80));
        return v;
    }
    if (ref<int32_t>(kPointers) > 0) {
        // The coffin scroll fills the screen from inside the inventory: item 11 was used and its message has not begun.
        const bool scroll = global(158) == 11 && global(160) == 2 && global(159) == 0;
        v.screen = scroll ? Screen::Page : Screen::Inventory;
        return v;
    }
    if (global(302)) { v.screen = Screen::Page; return v; } // help
    if (!ref<uint32_t>(kHero)) return v;
    v.direction = local(40) & 15;
    v.turn_unit = local(16); v.turn_rest = local(17);
    v.health = local(9);
    v.weapon = global(161);
    v.rounds = global(v.weapon == 43 ? 168 : v.weapon == 44 ? 169 : v.weapon == 7 ? 156 : 154);
    return v;
}
bool game_has_seen(Code c, bool down) {
    if (!g_installed || !win32::window_ready() || has_exited()) return true;
    if (c < 256) return bool(ref<uint8_t>(kKeys + uint32_t(c & 0x7f)) & (c & 0x80 ? 2 : 1)) == down;
    if (c == kButtonMiddle) return true;                    // the program ignores it
    return bool(ref<uint8_t>(kMouseButtons) >> (c - kButtonLeft) & 1) == down;
}
} // namespace ijh::input
