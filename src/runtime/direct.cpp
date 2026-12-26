// Calls by address without the original program. An address is only a name: of a function of the original that ours has taken the place of, or of a handler
// that make_thunk was given. src/reference/runtime has the other version of this file, which can also run the original's code.
#include "core/log.h"
#include "runtime/layout.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <csignal>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <unistd.h>
#include <unordered_map>

namespace ijh::guest {
namespace {
struct Function { const char* name; Handler run; };
constexpr uint32_t kMost = 16384, kStep = 16;
std::array<Function, kMost> g_thunks;
std::atomic<uint32_t> g_thunk_count{0};
std::unordered_map<addr, uint32_t> g_functions;                 // numbers of thunks; complete before the game starts

struct Ended {};                                                // thrown to leave the game's thread
thread_local bool t_is_game = false;
std::atomic<const char*> g_last_call{""};
std::atomic<bool> g_exited{false}, g_crashed{false};
std::atomic<uint32_t> g_exit_code{0};
constexpr uint32_t kFaultCode = 0xc0000005;                     // what Windows calls an access violation
void (*g_crash_hook)(const char*) = nullptr;

const Function* find(addr where) {
    if (where >= kCodeBase && where < kCodeBase + g_thunk_count * kStep) return &g_thunks[(where - kCodeBase) / kStep];
    const auto it = g_functions.find(where);
    return it == g_functions.end() ? nullptr : &g_thunks[it->second];
}

void on_signal(int sig, siginfo_t* info, void*) {
    if (!g_crashed.exchange(true)) {
        const std::string report = std::format("signal {} ({}), address {:#x}, last function {}", sig, sigabbrev_np(sig), uint64_t(reinterpret_cast<uintptr_t>(info->si_addr)), g_last_call.load());
        log::error(log::Cat::Compat, "the program failed: {}", report);
        if (g_crash_hook) g_crash_hook(report.c_str());
        if (t_is_game) {                                        // damaged files can cause this: the game ends, and the application tells why
            request_exit(kFaultCode);
            for (;;) pause();
        }
    }
    std::signal(sig, SIG_DFL);                                  // the instruction runs again and leaves a core
}
// A game that has used up its stack can only be reported from another one.
void use_signal_stack() {
    alignas(16) static std::array<uint8_t, 0x20000> memory;
    const stack_t s{.ss_sp = memory.data(), .ss_flags = 0, .ss_size = memory.size()};
    sigaltstack(&s, nullptr);
}
} // namespace

addr make_thunk(const char* name, Handler h, uint32_t) {
    const uint32_t n = g_thunk_count.fetch_add(1);
    if (n >= kMost) { log::error(log::Cat::Compat, "out of thunks"); return 0; }
    g_thunks[n] = {name, h};
    return kCodeBase + n * kStep;
}
addr set_function(addr where, const char* name, Handler h) {
    const auto old = g_functions.find(where);
    const addr previous = old == g_functions.end() ? 0 : kCodeBase + old->second * kStep;
    g_functions[where] = (make_thunk(name, h, 0) - kCodeBase) / kStep;
    return previous;
}
addr hook(addr where, const char* name, Handler h, uint32_t, uint32_t) { return set_function(where, name, h); }

uint32_t call_with(addr where, const Regs& with, std::initializer_list<uint32_t> args) {
    const Function* const f = find(where);
    if (!f) {
        log::error(log::Cat::Compat, "nothing stands for the original's function {:#x}, asked for after {}", where, g_last_call.load());
        request_exit(4);
        exit_thread(4);
    }
    std::array<uint32_t, 16> a{};
    std::ranges::copy(args, a.begin());
    g_last_call.store(f->name, std::memory_order_relaxed);
    Regs r = with;
    Call c{r, a.data(), f->name};
    f->run(c);
    return r.eax;
}
uint32_t thiscall(addr where, uint32_t ecx, std::initializer_list<uint32_t> args) { Regs r{}; r.ecx = ecx; return call_with(where, r, args); }
uint32_t call(addr where, std::initializer_list<uint32_t> args) { return thiscall(where, 0, args); }

bool start_function(addr where, std::string& error) {
    struct sigaction sa{};
    sa.sa_sigaction = on_signal;
    sa.sa_flags = SA_SIGINFO | SA_NODEFER | SA_ONSTACK;
    for (const int s : {SIGSEGV, SIGBUS, SIGILL, SIGFPE}) sigaction(s, &sa, nullptr);
    try {
        std::thread([where] {
            t_is_game = true;
            use_signal_stack();
            uint32_t code = 0;
            try { code = call(where); } catch (const Ended&) { code = g_exit_code; }
            request_exit(code);
        }).detach();
    } catch (const std::system_error& e) { error = std::string("cannot start the game's thread: ") + e.what(); return false; }
    return true;
}
bool on_guest_thread() { return t_is_game; }
void exit_thread(uint32_t) { throw Ended{}; }
void leave_if_ended() { if (t_is_game && g_exited) throw Ended{}; }

void request_exit(uint32_t code) {
    static std::atomic<bool> claimed{false};
    if (claimed.exchange(true)) return;
    g_exit_code = code;                               // before the flag: has_exited() reads both
    g_exited = true;
}
bool has_exited(uint32_t* code) {
    if (!g_exited) return false;
    if (code) *code = g_exit_code;
    return true;
}
bool crashed() { return g_crashed; }
void set_crash_hook(void (*h)(const char*)) { g_crash_hook = h; }
std::string describe(addr where) { const Function* const f = find(where); return f ? f->name : std::format("{:#x}", where); }
} // namespace ijh::guest
