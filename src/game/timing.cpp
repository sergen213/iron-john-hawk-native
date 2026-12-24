// The level loop (0x42b11c) reads the 72 Hz clock through 0x427760 at its start and then again and again until five
// ticks have passed: 14.4 pictures a second. Menus show pictures as fast as they can. Both now sleep; neither can tell.
#include "game/game.h"
#include "runtime/guest.h"
#include "win32/host.h"
#include <atomic>
#include <chrono>
#include <format>
#include <fstream>
#include <mutex>

namespace ijh::game {
using namespace guest;
namespace {
addr g_read_clock = 0;
std::atomic<uint64_t> g_steps{0};
std::ofstream g_state_log;
// One line per step of a level: what the simulation has made of it. Equal files mean equal games.
void log_state() {
    constexpr addr kObjects = 0x47d6e8, kSize = 0x43c;
    uint64_t h = 1469598103934665603u;
    int count = 0;
    for (int n = 0; n < 256; ++n) {
        const addr o = kObjects + addr(n) * kSize;
        if (!ref<uint32_t>(o)) continue;
        ++count;
        const auto mix = [&](addr from, uint32_t bytes) { for (uint32_t k = 0; k < bytes; ++k) h = (h ^ ref<uint8_t>(from + k)) * 1099511628211u; };
        mix(o + 0x0c, 24); mix(o + 0x6a, 2); mix(o + 0x70, 2);     // place, class, animation
    }
    g_state_log << std::format("{} level {} camera {} {} objects {} hero {:.3f} {:.3f} {:.3f} state {:016x}\n", g_steps.load(), ref<uint16_t>(0x51246c),
        ref<int32_t>(0x512428), ref<int32_t>(0x512424), count, ref<double>(kObjects + 0x0c), ref<double>(kObjects + 0x14), ref<double>(kObjects + 0x1c), h) << std::flush;  // the process ends without destructors
}
void read_clock(Call& c) {
    if (c.r.eip == 0x42b12d) {                                   // the start of the level loop
        ++g_steps;
        if (g_state_log.is_open()) log_state();
    }
    if (c.r.eip == 0x42b301 || c.r.eip == 0x42b7f9) win32::wait_tick(); // the two waiting loops
    c.r.eax = ref<uint32_t>(0x50e8d4);
}
} // namespace

void install_timing(const Settings&) { g_read_clock = hook(0x427760, "read clock", &read_clock, 0, 5); }
void log_states(const std::filesystem::path& file) { g_state_log.open(file); }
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
