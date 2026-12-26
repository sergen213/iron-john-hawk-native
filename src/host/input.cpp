// Keys and mouse between the application, which feeds them, and the game, which asks.
#include "host/internal.h"
#include "runtime/guest.h"
#include <utility>

namespace ijh::host {
namespace {
std::mutex g_mutex;
std::array<uint8_t, 256> g_keys{};
std::array<bool, 4> g_buttons{};
bool g_keeps_keys = false;
std::vector<KeyChange> g_kept_keys;
std::function<void(KeyChange)> g_listener;
Motion g_motion;
} // namespace

void feed_key(uint32_t code, bool down) {
    if (code >= 256) return;
    std::lock_guard l(g_mutex);
    const uint8_t v = down ? 0x80 : 0;
    if (std::exchange(g_keys[code], v) == v) return;          // a key that is held does not repeat
    const KeyChange change{uint8_t(code), down};
    if (g_keeps_keys) g_kept_keys.push_back(change);
    if (g_listener) g_listener(change);
}
void keep_keys(bool on) { std::lock_guard l(g_mutex); g_keeps_keys = on; g_kept_keys.clear(); }
std::vector<KeyChange> take_keys() { std::lock_guard l(g_mutex); return std::exchange(g_kept_keys, {}); }
std::array<uint8_t, 256> held_keys() { std::lock_guard l(g_mutex); return g_keys; }
void set_key_listener(std::function<void(KeyChange)> f) { std::lock_guard l(g_mutex); g_listener = std::move(f); }

void feed_mouse_motion(int dx, int dy) { std::lock_guard l(g_mutex); g_motion.x += dx; g_motion.y += dy; }
void feed_mouse_button(int button, bool down) { std::lock_guard l(g_mutex); if (button >= 0 && button < 4) g_buttons[size_t(button)] = down; }
Motion waiting_motion() { std::lock_guard l(g_mutex); return g_motion; }
Mouse take_mouse() { std::lock_guard l(g_mutex); const Motion m = std::exchange(g_motion, {}); return {m.x, m.y, g_buttons}; }
void forget_motion() { std::lock_guard l(g_mutex); g_motion = {}; }
void release_all_input() {
    for (uint32_t k = 0; k < 256; ++k) feed_key(k, false);
    std::lock_guard l(g_mutex);
    g_buttons = {}; g_motion = {};
}

// The game is not told that it lost the focus: it would give up its input devices and stop, while its clock runs on.
void post_focus(bool focused) { if (!focused) release_all_input(); }
void post_close() { guest::request_exit(0); }
} // namespace ijh::host
