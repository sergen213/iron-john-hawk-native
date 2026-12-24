#include "port/port.h"
#include "core/log.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <format>
#include <string_view>
#include <utility>

namespace ijh::port {
using namespace guest;
namespace {
constexpr addr kData = 0x441000, kDataEnd = 0x514000;             // everything the program can write, except stacks and heap
struct Range { addr from, to; };
// Written by other threads at any time: the 72 Hz clock and its lock (0x427694), and the queues, their index and the device state of the keyboard
// thread (0x40a4b0). Functions that change the keyboard's data themselves cannot be proven here.
constexpr Range kOtherThreads[] = {{0x50e8d4, 0x50e8dc}, {0x468c50, 0x468dd0}, {0x468eea, 0x468eec}, {0x468ff4, 0x4690f8}};
constexpr size_t kSlots = 512;
constexpr uint64_t kAlways = 2000, kThen = 64;                    // every call at first, later each 64th

struct Slot {
    Function f{};
    addr original = 0;
    bool varied = false;
    std::atomic<uint64_t> calls{0}, compared{0}, different{0};
};
std::array<Slot, kSlots> g_slots;
size_t g_used = 0;
Mode g_mode = Mode::Native;

bool shared(addr a) { for (const Range& r : kOtherThreads) if (a >= r.from && a < r.to) return true; return false; }

uint32_t run_original(const Slot& s, const Call& c) {
    const uint32_t* a = c.args;
    switch (s.f.stack_arguments) {
    case 0: return call_with(s.original, c.r);
    case 1: return call_with(s.original, c.r, {a[0]});
    case 2: return call_with(s.original, c.r, {a[0], a[1]});
    case 3: return call_with(s.original, c.r, {a[0], a[1], a[2]});
    case 4: return call_with(s.original, c.r, {a[0], a[1], a[2], a[3]});
    case 5: return call_with(s.original, c.r, {a[0], a[1], a[2], a[3], a[4]});
    default: return call_with(s.original, c.r, {a[0], a[1], a[2], a[3], a[4], a[5]});
    }
}
constexpr size_t kSize = kDataEnd - kData;
using State = std::vector<uint8_t>;
void save(State& to) { to.resize(kSize); std::memcpy(to.data(), ptr(kData), kSize); }
// Calls f(first, last) for the bytes in which the program's data differs from `other`, a small block at a time.
template <class F> void differences(const State& other, F f) {
    constexpr size_t kBlock = 256;
    for (size_t k = 0; k < kSize; k += kBlock) {
        const size_t n = std::min(kBlock, kSize - k);
        if (std::memcmp(ptr<uint8_t>(kData) + k, &other[k], n) != 0)
            for (size_t i = k; i < k + n; ++i) if (ref<uint8_t>(kData + addr(i)) != other[i] && !shared(kData + addr(i))) f(i);
    }
}
void restore(const State& from) { differences(from, [&](size_t i) { ref<uint8_t>(kData + addr(i)) = from[i]; }); }

// Inside the run of the original, its own parts are original too, and are compared by themselves on the way.
enum class Phase { Outside, Native, Original };
thread_local Phase t_phase = Phase::Outside;
constexpr size_t kDepth = 6;
thread_local size_t t_depth = 0;

// Runs both from the present state and leaves what the original has made of it.
void check(Slot& s, Call& c) {
    struct Buffers { State before, ours; std::vector<uint8_t> output_before, output_ours; };
    static thread_local std::array<Buffers, kDepth> buffers;
    auto& [before, ours, output_before, output_ours] = buffers[t_depth];
    const Regs entry = c.r;
    const auto output = s.f.output ? s.f.output(c) : Function::Output{};
    const auto keep = [&](std::vector<uint8_t>& to) { to.assign(ptr<uint8_t>(output.where), ptr<uint8_t>(output.where) + output.bytes); };
    save(before); keep(output_before);
    const Phase phase = std::exchange(t_phase, Phase::Native);
    s.f.run(c);
    const uint32_t result = c.r.eax;
    save(ours); keep(output_ours);
    restore(before);
    std::ranges::copy(output_before, ptr<uint8_t>(output.where));
    c.r = entry;
    t_phase = Phase::Original;
    ++t_depth;
    const uint32_t expected = c.r.eax = run_original(s, c);
    --t_depth;
    t_phase = phase;
    ++s.compared;
    std::string where;
    int count = 0;
    differences(ours, [&](size_t i) { if (count++ < 6) where += std::format(" {:#x}: {:02x} instead of {:02x}", kData + addr(i), ours[i], ref<uint8_t>(kData + addr(i))); });
    for (uint32_t i = 0; i < output.bytes; ++i)
        if (const uint8_t v = ref<uint8_t>(output.where + i); v != output_ours[i] && count++ < 6) where += std::format(" output+{:#x}: {:02x} instead of {:02x}", i, output_ours[i], v);
    const bool result_differs = (result ^ expected) & s.f.result;
    if ((count || result_differs) && s.different++ < 10)
        log::error(log::Cat::Simulation, "{} ({:#x}) differs in comparison {}: result {:#x} instead of {:#x}, {} bytes{}", s.f.name, s.f.where, s.compared.load(), result, expected, count, where);
}
void compare(Slot& s, Call& c) {
    if (s.f.vary && !std::exchange(s.varied, true)) {
        State real;
        save(real);
        const Regs entry = c.r;
        const auto output = s.f.output ? s.f.output(c) : Function::Output{};
        const std::vector<uint8_t> written(ptr<uint8_t>(output.where), ptr<uint8_t>(output.where) + output.bytes);
        std::mt19937 random(1998);
        for (int n = 0; n < s.f.variations; ++n) {
            s.f.vary(random, c.r);
            check(s, c);
            restore(real);
            std::ranges::copy(written, ptr<uint8_t>(output.where));
            c.r = entry;
        }
    }
    check(s, c);
}
template <size_t I> void enter(Call& c) {
    Slot& s = g_slots[I];
    const uint64_t n = s.calls++;
    if (g_mode == Mode::Compare && t_phase != Phase::Native && t_depth < kDepth && (n < kAlways || n % kThen == 0)) compare(s, c);
    else if (t_phase == Phase::Original) c.r.eax = run_original(s, c);
    else s.f.run(c);
}
template <size_t... I> constexpr std::array<Handler, sizeof...(I)> handlers(std::index_sequence<I...>) { return {&enter<I>...}; }
constexpr auto kHandlers = handlers(std::make_index_sequence<kSlots>());
} // namespace

Mode mode_from_environment() {
    const char* const v = std::getenv("IJH_PORT");
    const std::string_view s = v ? v : "native";
    return s == "original" ? Mode::Original : s == "compare" ? Mode::Compare : Mode::Native;
}
void install(Mode mode) {
    g_mode = mode;
    if (mode == Mode::Original) return;
    for (const auto list : {camera(), collision(), light(), physics()}) for (const Function& f : list) {
        if (g_used == kSlots) { log::error(log::Cat::Simulation, "too many rewritten functions"); return; }
        Slot& s = g_slots[g_used];
        s.f = f;
        s.original = hook(f.where, f.name, kHandlers[g_used], f.callee_pops ? f.stack_arguments * 4u : 0, f.prologue);
        ++g_used;
    }
    log::info(log::Cat::Simulation, "{} functions of the game are native{}", g_used, mode == Mode::Compare ? "; comparing them with the original" : "");
}
std::vector<Result> results() {
    std::vector<Result> r;
    for (size_t k = 0; k < g_used; ++k) { const Slot& s = g_slots[k]; r.push_back({s.f.name, s.f.where, s.calls, s.compared, s.different}); }
    return r;
}
} // namespace ijh::port
