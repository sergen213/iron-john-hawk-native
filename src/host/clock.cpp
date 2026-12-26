// The game's clock. Every tick runs on one thread, and everything that has a speed waits for it.
#include "host/internal.h"
#include "runtime/guest.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <ctime>

namespace ijh::host {
namespace {
struct Clock { int64_t period_ns = 1'000'000'000 / 72; bool running = false, released = false; };
std::mutex g_mutex;
std::condition_variable g_changed, g_ticked;
Clock g_clock;
std::recursive_mutex g_tick_mutex;
std::atomic<bool> g_held{false};
std::atomic<uint64_t> g_ticks{0};
std::atomic<int64_t> g_tick_time{0};
} // namespace

int64_t monotonic_ns() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1'000'000'000LL + t.tv_nsec; }

void run_clock(const std::function<void()>& tick) {
    int64_t due = 0;
    for (;;) {
        int64_t period;
        {
            std::unique_lock l(g_mutex);
            while (!g_clock.running && !g_clock.released && !guest::has_exited()) { g_changed.wait_for(l, std::chrono::milliseconds(100)); due = 0; }
            if (g_clock.released || guest::has_exited()) return;
            period = g_clock.period_ns;
        }
        const int64_t now = monotonic_ns();
        if (!due) due = now;
        due += period;
        // After a suspended system or a stopped debugger the game must not race through the lost time.
        if (now - due > 250'000'000) { log::debug(log::Cat::Timing, "clock skipped {} ms", (now - due) / 1'000'000); due = now; }
        const timespec t{time_t(due / 1'000'000'000), long(due % 1'000'000'000)};
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, nullptr);
        if (guest::has_exited()) return;
        if (g_held.load(std::memory_order_acquire)) { due = 0; continue; }
        { std::lock_guard l(g_tick_mutex); tick(); }
        g_tick_time = due;
        { std::lock_guard l(g_mutex); ++g_ticks; }
        g_ticked.notify_all();
    }
}
void set_clock_rate(int n) { std::lock_guard l(g_mutex); if (n > 0) g_clock.period_ns = 1'000'000'000 / n; }
void start_clock() { { std::lock_guard l(g_mutex); g_clock.running = true; g_clock.released = false; } g_changed.notify_all(); }
void stop_clock() { { std::lock_guard l(g_mutex); g_clock.released = true; g_clock.running = false; } g_changed.notify_all(); }
std::recursive_mutex& clock_mutex() { return g_tick_mutex; }
void hold_clock(bool on) { g_held.store(on, std::memory_order_release); }
uint64_t clock_ticks() { return g_ticks; }
int64_t tick_time() { return g_tick_time; }
void wait_tick() {
    std::unique_lock l(g_mutex);
    const uint64_t before = g_ticks;
    while (g_ticks == before && g_clock.running && !guest::has_exited()) g_ticked.wait_for(l, std::chrono::milliseconds(50));
}
} // namespace ijh::host
