#include "game/game.h"
#include "win32/host.h"
#include <chrono>
#include <mutex>

namespace ijh::game {
void install_timing(const Settings&) {}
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
