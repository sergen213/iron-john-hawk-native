// The level loop (0x42b11c) reads the 72 Hz clock through 0x427760 at its start and then again and again until five
// ticks have passed: 14.4 pictures a second. Menus show pictures as fast as they can. Both now sleep; neither can tell.
#include "game/game.h"
#include "runtime/guest.h"
#include "win32/host.h"
#include <atomic>
#include <chrono>
#include <mutex>

namespace ijh::game {
using namespace guest;
namespace {
addr g_read_clock = 0;
std::atomic<uint64_t> g_steps{0};
void read_clock(Call& c) {
    if (c.r.eip == 0x42b12d) ++g_steps;                          // the start of the level loop
    if (c.r.eip == 0x42b301 || c.r.eip == 0x42b7f9) win32::wait_tick(); // the two waiting loops
    c.r.eax = ref<uint32_t>(0x50e8d4);
}
} // namespace

void install_timing(const Settings&) { g_read_clock = hook(0x427760, "read clock", &read_clock, 0, 5); }
uint64_t level_steps() { return g_steps; }
Rates rates() {
    using clock = std::chrono::steady_clock;
    static std::mutex m;
    static clock::time_point last = clock::now();
    static uint64_t ticks = win32::clock_ticks();
    static Rates value;
    std::lock_guard l(m);
    const auto now = clock::now();
    if (const double s = std::chrono::duration<double>(now - last).count(); s >= 1) {
        const uint64_t t = win32::clock_ticks();
        value.ticks = double(t - ticks) / s;
        ticks = t; last = now;
    }
    return value;
}
} // namespace ijh::game
