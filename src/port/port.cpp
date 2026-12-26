#include "port/port.h"
#include "core/log.h"
#include "port/resources_files.h"
#include "port/resources_journal.h"
#include "port/script_rehearsal.h"
#include "win32/host.h"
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
// Written by other threads at any time: the 72 Hz clock and its lock (0x427694), and the queues, their index, the last result and the device state of the keyboard
// thread (0x40a4b0). Functions that change the keyboard's data themselves cannot be proven here.
constexpr Range kOtherThreads[] = {{0x50e8d4, 0x50e8dc}, {0x468c50, 0x468dd0}, {0x468ed4, 0x468ed8}, {0x468eea, 0x468eec}, {0x468ff4, 0x4690f8}};
// Where the original puts texts together and what its C library keeps for itself; nothing else reads it, so ours does not write it.
// The library's time zone and its threads, the heap's lock, the parts of a resource's name (0x41841c), the areas on a way (0x40f1a8).
constexpr Range kScratch[] = {{0x448fc2, 0x448fd0}, {0x469300, 0x469318}, {0x4ee630, 0x4ee634}, {0x4ee638, 0x4eed54}, {0x4e3c18, 0x4e40c8}, {0x513200, 0x513990},
    // Names of files and messages about texts (0x404d20, 0x405708, 0x407848, 0x414a00, 0x414d88, 0x428ff4, 0x42bea0, 0x42c008).
    {0x45a470, 0x45a870}, {0x45b070, 0x45b4f0}, {0x460660, 0x460770}, {0x4e67d0, 0x4e6c50}, {0x4e6cd0, 0x4e70e8}, {0x512576, 0x51277e}, {0x5127a6, 0x5129ae}};
// Screens: numbers of 0x40120c about the present picture, a count of buffers, the name of a dialog's picture, a path and a setting without use, and marks
// that settings were read (0x404c74, 0x4047a0, 0x403898).
constexpr Range kScreenScratch[] = {{0x442fb2, 0x442fe8}, {0x447094, 0x447098}, {0x4688d4, 0x4689d4}, {0x44f05c, 0x44f160}, {0x4448bc, 0x4448c0}, {0x459d24, 0x459e2c}};
constexpr size_t kSlots = 512;
constexpr uint64_t kAlways = 2000, kThen = 64;                    // every call at first, later each 64th

struct Slot {
    Function f{};
    addr original = 0;
    bool varied = false;
    std::atomic<uint64_t> calls{0}, compared{0}, different{0}, by_chance{0};
};
std::array<Slot, kSlots> g_slots;
size_t g_used = 0;
Mode g_mode = Mode::Native;

// Fields of a script's picture that the original copies from its stack without having set them (0x41e354): two that nothing reads, and the palette, which only
// pictures of palette numbers need; those a script loads are never of that kind.
bool is_unset_field(addr a) {
    constexpr addr kSlots = 0x4eefc0, kSlot = 50, kCount = 256, kType = 6;
    if (a < kSlots || a >= kSlots + kCount * kSlot) return false;
    const addr at = (a - kSlots) % kSlot;
    return (at >= 30 && at < 38) || (at >= 46 && ref<uint32_t>(a - at + kType) <= 2);
}
// Where the parameters of a procedure lie, on the stack of its caller. The list grows downwards; what lies below the running procedure was left by those that
// have ended, and is written again before it is read.
bool is_left_pointer(addr a) {
    constexpr addr kPointers = 0x4f2b20, kCount = 32;
    return a >= kPointers && a < kPointers + kCount * 4 && (a - kPointers) / 4 < ref<uint16_t>(0x50e5a2);
}
bool shared(addr a) {
    if (is_unset_field(a) || is_left_pointer(a)) return true;
    for (const Range& r : kOtherThreads) if (a >= r.from && a < r.to) return true;
    for (const Range& r : kScratch) if (a >= r.from && a < r.to) return true;
    for (const Range& r : kScreenScratch) if (a >= r.from && a < r.to) return true;
    return false;
}

uint32_t run_original(const Slot& s, const Call& c) {
    const uint32_t* a = c.args;
    switch (s.f.stack_arguments) {
    case 0: return call_with(s.original, c.r);
    case 1: return call_with(s.original, c.r, {a[0]});
    case 2: return call_with(s.original, c.r, {a[0], a[1]});
    case 3: return call_with(s.original, c.r, {a[0], a[1], a[2]});
    case 4: return call_with(s.original, c.r, {a[0], a[1], a[2], a[3]});
    case 5: return call_with(s.original, c.r, {a[0], a[1], a[2], a[3], a[4]});
    case 6: return call_with(s.original, c.r, {a[0], a[1], a[2], a[3], a[4], a[5]});
    default: return call_with(s.original, c.r, {a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]});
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

struct Saved { Function::Output at; std::vector<uint8_t> bytes; }; // memory outside of the program's data
std::vector<Saved> save_outputs(const Slot& s, const Call& c) {
    std::vector<Function::Output> places;
    if (s.f.outputs) s.f.outputs(c, places);
    std::vector<Saved> to;
    for (const auto& p : places) if (p.where && p.bytes) to.push_back({p, {ptr<uint8_t>(p.where), ptr<uint8_t>(p.where) + p.bytes}});
    return to;
}
void put_back(const std::vector<Saved>& from) { for (const Saved& s : from) std::ranges::copy(s.bytes, ptr<uint8_t>(s.at.where)); }

// Inside the run of the original, its own parts are original too, and are compared by themselves on the way.
enum class Phase { Outside, Native, Original };
thread_local Phase t_phase = Phase::Outside;
constexpr size_t kDepth = 6;
thread_local size_t t_depth = 0;

// Keeps the clock from ticking. The sound library's lock holds its ticks back, so one that had begun is over once we have it.
class StillClock {
public:
    explicit StillClock(bool wanted) : wanted_(wanted) { if (wanted_) { if (!count_++) win32::hold_clock(true); call(ref<addr>(0x43f424)); } }
    ~StillClock() { if (wanted_) { if (!--count_) win32::hold_clock(false); call(ref<addr>(0x43f4a0)); } }
    StillClock(const StillClock&) = delete;
private:
    static thread_local inline int count_ = 0;
    bool wanted_;
};

// Runs both from the present state and leaves what the original has made of it.
void check(Slot& s, Call& c) {
    struct Buffers { State before, ours; std::vector<uint8_t> output_before, output_ours; };
    static thread_local std::array<Buffers, kDepth> buffers;
    auto& [before, ours, output_before, output_ours] = buffers[t_depth];
    const Regs entry = c.r;
    const StillClock still(s.f.stops_clock);
    const auto voices = s.f.plays_sounds ? win32::voices() : nullptr;
    const auto output = s.f.output ? s.f.output(c) : Function::Output{};
    const auto keep = [&](std::vector<uint8_t>& to) { to.assign(ptr<uint8_t>(output.where), ptr<uint8_t>(output.where) + output.bytes); };
    save(before); keep(output_before);
    const auto more_before = save_outputs(s, c);
    auto more_ours = more_before;
    journal::begin_ours();
    const Phase phase = std::exchange(t_phase, Phase::Native);
    s.f.run(c);
    const uint32_t result = c.r.eax;
    save(ours); keep(output_ours);
    for (Saved& m : more_ours) std::copy_n(ptr<uint8_t>(m.at.where), m.at.bytes, m.bytes.begin());
    journal::take_back();
    put_back(more_before);
    restore(before);
    std::ranges::copy(output_before, ptr<uint8_t>(output.where));
    if (voices) win32::set_voices(voices);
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
    for (const Saved& m : more_ours) if (!journal::released(m.at.where) && !journal::released(m.at.where - 4))   // blocks begin 4 bytes earlier
        for (uint32_t i = 0; i < m.at.bytes; ++i)
            if (const uint8_t v = ref<uint8_t>(m.at.where + i); v != m.bytes[i] && count++ < 6) where += std::format(" output {:#x}+{:#x}: {:02x} instead of {:02x}", m.at.where, i, m.bytes[i], v);
    if (const std::string effects = journal::judge(); !effects.empty()) { ++count; where += effects; }
    const bool result_differs = (result ^ expected) & s.f.result;
    if ((count || result_differs) && s.f.by_chance) {
        Regs first = entry;
        if (s.f.by_chance({first, c.args, c.name}, expected)) { ++s.by_chance; return; }
    }
    if ((count || result_differs) && s.different++ < 10)
        log::error(log::Cat::Simulation, "{} ({:#x}) differs in comparison {}: result {:#x} instead of {:#x}, {} bytes{}", s.f.name, s.f.where, s.compared.load(), result, expected, count, where);
}
void try_variations(Slot& s, Call& c) {
    if ((s.f.vary || s.f.vary_call) && !std::exchange(s.varied, true)) {
        State real;
        save(real);
        const Regs entry = c.r;
        const std::vector<uint32_t> arguments(c.args, c.args + s.f.stack_arguments);
        const auto output = s.f.output ? s.f.output(c) : Function::Output{};
        const std::vector<uint8_t> written(ptr<uint8_t>(output.where), ptr<uint8_t>(output.where) + output.bytes);
        const auto more = save_outputs(s, c);
        std::mt19937 random(1998);
        for (int n = 0; n < s.f.variations; ++n) {
            journal::begin_trial();
            if (s.f.vary) s.f.vary(random, c.r); else s.f.vary_call(random, c);
            const auto varied = save_outputs(s, c);
            check(s, c);
            restore(real);
            put_back(varied);
            put_back(more);
            journal::end_trial();
            std::ranges::copy(written, ptr<uint8_t>(output.where));
            c.r = entry;
            std::ranges::copy(arguments, c.args);
        }
        if (s.by_chance) log::info(log::Cat::Simulation, "{}: {} of {} invented situations left to chance", s.f.name, s.by_chance.load(), s.f.variations);
    }
}
void compare(Slot& s, Call& c) {
    try_variations(s, c);
    check(s, c);
}
void probe_all() {
    static const addr memory = alloc(64);
    static uint32_t arguments[8];
    for (size_t k = 0; k < g_used; ++k) if (Slot& s = g_slots[k]; s.f.probe && !s.varied) {
        Regs r{};
        Call c{r, arguments, s.f.name};
        s.f.probe(c, memory);
        try_variations(s, c);
    }
}
template <size_t I> void enter(Call& c) {
    Slot& s = g_slots[I];
    const uint64_t n = s.calls++;
    constexpr addr kCamera = 0x42a910, kStep = 0x42b11c;      // the loop of a level, and what it calls before each picture
    if (g_mode == Mode::Compare && (s.f.where == kCamera || s.f.where == kStep) && n == 5) probe_all();
    if (g_mode == Mode::Compare && s.f.prove && t_phase != Phase::Native) {
        const bool equal = s.f.prove(c, s.original);
        if (!s.f.shown_by) { ++s.compared; s.different += !equal; }
        return;
    }
    if (g_mode == Mode::Compare && t_phase != Phase::Native && !s.f.only_trials && t_depth < kDepth && (n < kAlways || n % kThen == 0)) compare(s, c);
    else if (t_phase == Phase::Original) c.r.eax = run_original(s, c);
    else s.f.run(c);
}
template <size_t... I> constexpr std::array<Handler, sizeof...(I)> handlers(std::index_sequence<I...>) { return {&enter<I>...}; }
constexpr auto kHandlers = handlers(std::make_index_sequence<kSlots>());
} // namespace

Rehearsal::Rehearsal() : before_(int(std::exchange(t_phase, Phase::Native))) {}
Rehearsal::~Rehearsal() { t_phase = Phase(before_); }
bool rehearsing() { return g_mode == Mode::Compare && t_phase == Phase::Native; }

Mode mode_from_environment() {
    const char* const v = std::getenv("IJH_PORT");
    const std::string_view s = v ? v : "native";
    return s == "original" ? Mode::Original : s == "compare" ? Mode::Compare : Mode::Native;
}
void install(Mode mode) {
    g_mode = mode;
    if (mode == Mode::Original) return;
    if (mode == Mode::Compare) rehearsal::prepare();              // copies the code before anything is changed in it
    files::install();
    if (mode == Mode::Compare) journal::install();
    struct List { std::string_view name; std::span<const Function> functions; };
    const char* const only = std::getenv("IJH_PORT_ONLY");
    const std::string wanted = std::format(",{},", only ? only : "");
    for (const List& list : {List{"areas", areas()}, List{"camera", camera()}, List{"collision", collision()}, List{"drawing", drawing()}, List{"levels", levels()}, List{"light", light()}, List{"media", media()}, List{"physics", physics()}, List{"search", search()}, List{"resources", resources()}, List{"scripts", scripts()}, List{"screens", screens()}}) if (!only || wanted.contains(std::format(",{},", list.name))) for (const Function& f : list.functions) {
        if (g_used == kSlots) { log::error(log::Cat::Simulation, "too many rewritten functions"); return; }
        Slot& s = g_slots[g_used];
        s.f = f;
        s.original = hook(f.where, f.name, kHandlers[g_used], f.callee_pops ? f.stack_arguments * 4u : 0, f.prologue);
        ++g_used;
    }
    log::info(log::Cat::Simulation, "{} functions of the game are native{}", g_used, mode == Mode::Compare ? "; comparing them with the original" : "");
}
bool written_by_others(addr a) { return shared(a); }
addr original_of(addr where) {
    for (size_t k = 0; k < g_used; ++k) if (g_slots[k].f.where == where) return g_slots[k].original;
    return 0;
}
std::vector<Result> results() {
    std::vector<Result> r;
    for (size_t k = 0; k < g_used; ++k) { const Slot& s = g_slots[k]; r.push_back({s.f.name, s.f.where, s.f.shown_by, s.calls, s.compared, s.different, s.by_chance}); }
    return r;
}
} // namespace ijh::port
