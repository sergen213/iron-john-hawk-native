// The way of a finished picture to the application, and the rate of the monitor.
#include "host/internal.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>

namespace ijh::host {
namespace {
Options g_options;
Application* g_application = nullptr;
Frame g_back{};
std::atomic<bool> g_window_ready{false};
} // namespace

void install(const Options& o, Application& a) { g_options = o; g_application = &a; }
const Options& options() { return g_options; }
Application& application() { return *g_application; }

void present(const Frame& f) { g_application->present(f); }
void wait_for_monitor() {
    using clock = std::chrono::steady_clock;
    static clock::time_point last;
    const auto due = last + std::chrono::nanoseconds(1'000'000'000 / 70);
    std::this_thread::sleep_until(due);
    last = std::max(due, clock::now());
}
void set_back_buffer(const Frame& f) { g_back = f; }
Frame back_buffer() { return g_back; }
void set_window_ready(bool ready) { g_window_ready = ready; }
bool window_ready() { return g_window_ready; }
} // namespace ijh::host
