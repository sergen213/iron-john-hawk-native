#include "port/script_rehearsal.h"
#include "core/log.h"
#include "port/data.h"
#include "port/script.h"
#include <algorithm>
#include <deque>
#include <format>
#include <map>
#include <unordered_map>
#include <utility>

namespace ijh::port::rehearsal {
using namespace guest;
namespace {
constexpr addr kCode = 0x401000, kCodeEnd = 0x43f000, kRelocations = 0x514000, kRelocationsEnd = 0x518600;
constexpr addr kData = 0x441000, kDataEnd = 0x514000;
constexpr uint32_t kArena = 1 << 18;      // for the memory that is taken during a rehearsal

// How a parameter of an effect is written down. An address of the caller's own variable means nothing, but its contents may.
enum class Read : uint8_t { No, Full, Half, Byte, Text, HalfAt, FullAt, Parameters };
enum class Answer : uint8_t { Nothing, Truth, Few, Level, Address, Memory };
enum class Gives : uint8_t { Nothing, NumberAtEdx, NumberAtEbx, NumberAtEax, PictureAtEdx, ZeroAtEax };
struct Effect {
    addr where;
    const char* name;
    Read eax = Read::No, edx = Read::No, ebx = Read::No, ecx = Read::No;
    Answer answer = Answer::Nothing;
    Gives gives = Gives::Nothing;
    uint8_t stack = 0;                    // 16-bit or 32-bit parameters on the stack, which the function removes
    uint32_t wide = 0;                    // bit set of those with 32 bits
};
using enum Read;
constexpr addr kMessage = 0x40697c, kGiveUp = 0x406a7c;       // (format, ...) on the stack
constexpr Effect kEffects[] = {
    {kMessage, "message"}, {kGiveUp, "give up"},
    {0x40b898, "take memory", Full, No, No, No, Answer::Memory},
    {0x40b8f8, "give memory back", FullAt, No, No, No, Answer::Nothing, Gives::ZeroAtEax},
    {0x42f5b0, "load a picture", Text, No, No, No, Answer::Truth, Gives::PictureAtEdx},
    {0x42f718, "drop a picture", Full},
    {0x42fe80, "draw a picture", Full, Full, Full, Half},
    {0x42fc0c, "draw a text", Full, Full, Text, Full},
    {0x42fd48, "draw a line", Full, Full, Full, Full, Answer::Nothing, Gives::Nothing, 1},
    {0x42fea0, "draw a box", Full, Full, Full, Full, Answer::Nothing, Gives::Nothing, 1},
    {0x42e77c, "show the picture"}, {0x42ef1c, "draw to the screen"},
    {0x42d158, "create a buffer", Full, Full, Full, No, Answer::Truth},
    {0x42d17c, "lock the screen"}, {0x42ee94, "unlock the screen"},
    {0x42eb8c, "copy the screen", Full, No, No, No, Answer::Truth},
    {0x42ea6c, "drop a buffer", Full}, {0x42ef30, "draw to a buffer", Full}, {0x42ede4, "lock a buffer", Full}, {0x42ee9c, "unlock a buffer", Full},
    {0x430054, "draw a buffer scaled", Full, Full, Full, Full, Answer::Nothing, Gives::Nothing, 8, 1 << 2},
    {0x42668c, "load a sound", Text, No, No, No, Answer::Truth, Gives::NumberAtEdx}, {0x4267b0, "load a voice", Text, No, No, No, Answer::Truth, Gives::NumberAtEdx},
    {0x4268d4, "drop a sound", Half}, {0x426970, "hold a sound", Half, No, No, No, Answer::Address}, {0x426990, "let go of a sound", Half},
    {0x426dfc, "play a sound", Full}, {0x4271c8, "repeat a sound", Full, Full}, {0x42737c, "stop a sound", Full},
    {0x4273c8, "state of a sound", Full, No, No, No, Answer::Few}, {0x4273f8, "set a volume", Full, Byte}, {0x427464, "volume", Full, No, No, No, Answer::Level},
    {0x427474, "pause the sounds"}, {0x4274cc, "resume the sounds"},
    {0x417ea0, "play a track", Half}, {0x417c04, "pause the track"}, {0x417c60, "resume the track"}, {0x427bc4, "play a film", Text},
    {0x405820, "open a file", Text, Byte, No, No, Answer::Truth, Gives::NumberAtEbx}, {0x405888, "open a store", Text, Byte, No, No, Answer::Truth, Gives::NumberAtEbx},
    {0x4058f0, "close", Half}, {0x40593c, "write", HalfAt, Full, Full, Half}, {0x405964, "read", No, Full, Full, Half, Answer::Nothing, Gives::NumberAtEax},
    {0x4339c4, "delete a file", Text}, {0x41926c, "delete a store", Text}, {0x40a190, "write a setting", Text, Text, Full, Text},
    {0x4297d8, "dialog for saving", Full, No, No, No, Answer::Truth}, {0x42985c, "dialog for loading", Full, No, No, No, Answer::Truth}, {0x4298b8, "dialog for options"},
    {0x40add4, "read the keyboard"}, {0x426530, "save a picture of the screen"},
    {0x40c694, "start the pointer"}, {0x40c820, "read the pointer"}, {0x40c754, "draw the pointer"}, {0x40c6ec, "stop the pointer"},
    {0x41e354, "run a procedure", Full, Full, Full, Parameters}, {0x4264bc, "tell an object", Full, Full, Parameters}, {0x426488, "run its own procedure", Full, Full, Parameters},
};

enum class Phase : uint8_t { Outside, Ours, Theirs };
struct Notebook { Phase phase = Phase::Outside; std::vector<std::string> notes; uint32_t taken = 0; uint64_t seed = 0; };
thread_local Notebook t_book;
addr g_copy = 0, g_arena = 0, g_trampolines = 0;
std::map<addr, addr> g_beginnings;        // of functions whose entry in the copy leads elsewhere: code that runs them there
struct Checked { Function f; std::atomic<uint64_t> calls{0}; };
std::deque<Checked> g_checked;

addr in_copy(addr a) { return a - kCode + g_copy; }
addr original_of(addr a) {
    if (const auto it = g_beginnings.find(a); it != g_beginnings.end()) return it->second;
    return a >= kCode && a < kCodeEnd ? in_copy(a) : a;
}
void jump(addr at, addr to) {
    ref<uint8_t>(at) = 0xe9;
    const uint32_t distance = to - (at + 5);
    std::memcpy(ptr<uint8_t>(at) + 1, &distance, 4);
}
uint32_t pass(addr function, const Regs& r, const uint32_t* a, int count) {
    switch (count) {
    case 0: return call_with(function, r);
    case 1: return call_with(function, r, {a[0]});
    case 2: return call_with(function, r, {a[0], a[1]});
    default: return call_with(function, r, {a[0], a[1], a[2]});
    }
}

uint32_t scatter(uint64_t x) {            // splitmix64
    x += 0x9e3779b97f4a7c15; x = (x ^ x >> 30) * 0xbf58476d1ce4e5b9; x = (x ^ x >> 27) * 0x94d049bb133111eb;
    return uint32_t(x ^ x >> 31);
}
// Texts of scripts must be equal. For its own messages the original has other words than we.
std::string printed(const uint32_t* a) { return std::strcmp(ptr<const char>(a[0]), "%s") == 0 ? ptr<const char>(a[1]) : ""; }
void write_down(std::string& to, Read how, uint32_t v) {
    switch (how) {
    case No: return;
    case Full: to += std::format(" {:#x}", v); return;
    case Half: to += std::format(" {:#x}", v & 0xffff); return;
    case Byte: to += std::format(" {:#x}", v & 0xff); return;
    case Text: to += std::format(" \"{}\"", v ? ptr<const char>(v) : "(none)"); return;
    case HalfAt: to += std::format(" [{:#x}]", ref<uint16_t>(v)); return;
    case FullAt: to += std::format(" [{:#x}]", ref<uint32_t>(v)); return;
    case Parameters: {
        const auto& p = ref<script::Parameters>(v);
        to += " (";
        for (int n = 0; n < p.count; ++n) to += std::format("{} ", p.values[n]);
        to += ")";
    }
    }
}
uint32_t note(const Effect& e, const Regs& r, const uint32_t* stack) {
    std::string text = e.name;
    if (e.where == kMessage || e.where == kGiveUp) text += " " + printed(stack);
    write_down(text, e.eax, r.eax); write_down(text, e.edx, r.edx); write_down(text, e.ebx, r.ebx); write_down(text, e.ecx, r.ecx);
    for (int n = 0; n < e.stack; ++n) write_down(text, e.wide >> n & 1 ? Full : Half, stack[n]);
    const uint32_t chance = scatter(t_book.seed + t_book.notes.size());
    t_book.notes.push_back(std::move(text));
    switch (e.gives) {
    case Gives::Nothing: break;
    case Gives::NumberAtEdx: ref<uint16_t>(r.edx) = uint16_t(chance >> 8 & 0x3f); break;
    case Gives::NumberAtEbx: ref<uint16_t>(r.ebx) = uint16_t(chance >> 8 & 0x3f); break;
    case Gives::NumberAtEax: ref<uint16_t>(r.eax) = uint16_t(chance >> 8); break;
    case Gives::PictureAtEdx: for (uint32_t n = 0; n < sizeof(script::Picture); ++n) ptr<uint8_t>(r.edx)[n] = uint8_t(chance >> n % 24); break;
    case Gives::ZeroAtEax: ref<uint32_t>(r.eax) = 0; break;
    }
    switch (e.answer) {
    case Answer::Nothing: return 0;
    case Answer::Truth: return chance % 4 != 0;
    case Answer::Few: return chance % 4;
    case Answer::Level: return chance % 128;
    case Answer::Address: return 0x1000 + chance % 0x1000 * 16;
    case Answer::Memory: break;
    }
    const uint32_t at = t_book.taken;
    if (r.eax > kArena - at) return 0;
    t_book.taken += (r.eax + 15) & ~15u;
    return g_arena + at;
}
const Effect* effect_at(addr where) {
    static const auto all = [] { std::unordered_map<addr, const Effect*> m; for (const Effect& e : kEffects) m[e.where] = &e; return m; }();
    const auto it = all.find(where);
    return it == all.end() ? nullptr : it->second;
}
void on_effect(Call& c) {
    static const auto all = [] { std::unordered_map<const char*, const Effect*> m; for (const Effect& e : kEffects) m[e.name] = &e; return m; }();
    c.r.eax = note(*all.at(c.name), c.r, c.args);
}
// A function of the original that we have rewritten, called by the rehearsing original.
void on_checked(Call& c) {
    Checked& k = *std::ranges::find(g_checked, c.name, [](const Checked& x) { return x.f.name; });
    const uint64_t n = k.calls++;
    const bool now = t_book.phase == Phase::Theirs && (n < 2000 || n % 64 == 0);
    c.r.eax = pass(now ? k.f.where : original_of(k.f.where), c.r, c.args, k.f.stack_arguments);
}

struct Range { addr where; uint32_t bytes; };
std::vector<Range> ranges() {             // that a script changes; the first is compared without what other threads write
    static const addr seed = call_with(0x434f65, Regs{});     // of the program's random numbers
    std::vector<Range> r{{kData, kDataEnd - kData}, {seed, 4}, {g_arena, t_book.taken}};
    if (map().used && map().cells) r.push_back({map().cells, uint32_t(map().columns) * map().rows * 4});
    return r;
}
using Image = std::vector<std::vector<uint8_t>>;
void save(Image& to, const std::vector<Range>& where) {
    to.resize(where.size());
    for (size_t n = 0; n < where.size(); ++n) to[n].assign(ptr<uint8_t>(where[n].where), ptr<uint8_t>(where[n].where) + where[n].bytes);
}
template <class F> void differences(const Image& other, const std::vector<Range>& where, F f) {
    constexpr size_t kBlock = 256;
    for (size_t n = 0; n < where.size(); ++n)
        for (size_t k = 0; k < other[n].size(); k += kBlock) {
            const size_t size = std::min(kBlock, other[n].size() - k);
            const uint8_t* const now = ptr<uint8_t>(where[n].where) + k;
            if (std::memcmp(now, &other[n][k], size) == 0) continue;
            for (size_t i = 0; i < size; ++i)
                if (const addr a = where[n].where + addr(k + i); now[i] != other[n][k + i] && !written_by_others(a)) f(a, other[n][k + i]);
        }
}
void restore(const Image& from, const std::vector<Range>& where) { differences(from, where, [](addr a, uint8_t v) { ref<uint8_t>(a) = v; }); }

bool rehearse(const Subject& s, const Regs& entry, uint32_t* stack, bool tell = true) {
    struct Buffers { Image before, ours; };
    static thread_local std::deque<Buffers> buffers;
    static thread_local size_t depth = 0;
    static thread_local uint64_t count = 0;
    if (buffers.size() == depth) buffers.emplace_back();
    auto& [before, ours] = buffers[depth++];
    Notebook outer = std::exchange(t_book, {});
    t_book.taken = outer.taken;
    t_book.seed = scatter(++count) * uint64_t(0x100000001);
    const std::vector<Range> where = ranges();
    save(before, where);

    t_book.phase = Phase::Ours;
    Regs r = entry;
    Call c{r, stack, "rehearsal"};
    s.run(c);
    const std::vector<std::string> our_notes = std::move(t_book.notes);
    const uint32_t our_result = r.eax, our_memory = t_book.taken - outer.taken;
    save(ours, where);
    const std::vector<uint8_t> our_arena(ptr<uint8_t>(g_arena + outer.taken), ptr<uint8_t>(g_arena + outer.taken) + our_memory);
    restore(before, where);
    std::memset(ptr(g_arena + outer.taken), 0, our_memory);

    t_book.notes.clear(); t_book.taken = outer.taken;
    t_book.phase = Phase::Theirs;
    const uint32_t their_result = pass(original_of(s.where), entry, stack, s.stack_arguments);
    std::string text;
    int bytes = 0;
    differences(ours, where, [&](addr a, uint8_t v) { if (bytes++ < 6) text += std::format(" {:#x}: {:02x} instead of {:02x}", a, v, ref<uint8_t>(a)); });
    if (our_memory != t_book.taken - outer.taken || !std::ranges::equal(our_arena, std::span(ptr<uint8_t>(g_arena + outer.taken), our_memory))) text += " taken memory differs";
    if ((our_result ^ their_result) & s.result) text += std::format(" result {:#x} instead of {:#x}", our_result, their_result);
    if (our_notes != t_book.notes) {
        const auto [a, b] = std::ranges::mismatch(our_notes, t_book.notes);
        text += std::format(" effect {}: {} instead of {}", a - our_notes.begin() + 1, a == our_notes.end() ? "none" : *a, b == t_book.notes.end() ? "none" : *b);
    }
    std::memset(ptr(g_arena + outer.taken), 0, t_book.taken - outer.taken);
    restore(before, where);
    t_book = std::move(outer);
    --depth;
    static std::atomic<int> told{0};
    if (tell && !text.empty() && told++ < 40)
        log::error(log::Cat::Simulation, "{:#x} differs in rehearsal {}: {} bytes{}{}", s.where, count, bytes, text, script::describe(s.where, entry));
    return text.empty();
}
} // namespace

void prepare() {
    g_copy = alloc_pages(kCodeEnd - kCode, true);
    g_trampolines = alloc_pages(0x1000, true);
    g_arena = alloc(kArena);
    std::memcpy(ptr(g_copy), ptr(kCode), kCodeEnd - kCode);
    // Addresses of code within the code: tables of jumps and the like. The program's table of relocations names them.
    for (addr p = kRelocations; p + 8 <= kRelocationsEnd && ref<uint32_t>(p + 4) >= 8; p += ref<uint32_t>(p + 4))
        for (addr q = p + 8; q < p + ref<uint32_t>(p + 4); q += 2) {
            const uint16_t e = ref<uint16_t>(q);
            const addr place = 0x400000 + ref<uint32_t>(p) + (e & 0xfff);
            if (e >> 12 != 3 || place < kCode || place >= kCodeEnd) continue;
            uint32_t& v = ref<uint32_t>(in_copy(place));
            if (v >= kCode && v < kCodeEnd) v = in_copy(v);
        }
    for (const Effect& e : kEffects) jump(in_copy(e.where), make_thunk(e.name, &on_effect, e.stack * 4u));
}
bool comparing() { return g_copy != 0; }
bool active() { return t_book.phase == Phase::Ours; }
void check_on_the_way(const Function& f) {
    const addr entry = in_copy(f.where), beginning = g_trampolines + addr(g_beginnings.size()) * 32;
    // An effect's entry has been overwritten already, but its first instructions hold no addresses within the code.
    std::memcpy(ptr(beginning), ptr(f.where), f.prologue);
    jump(beginning + f.prologue, entry + f.prologue);
    g_beginnings[f.where] = beginning;
    if (effect_at(f.where)) return;
    g_checked.emplace_back().f = f;
    jump(entry, make_thunk(f.name, &on_checked, f.callee_pops ? f.stack_arguments * 4u : 0));
}
uint32_t call(addr function, const Regs& r, std::initializer_list<uint32_t> stack) {
    if (const Effect* const e = effect_at(function)) return note(*e, r, stack.begin());
    return call_with(original_of(function), r, stack);
}
bool prove(const Subject& s, Call& c, addr original) {
    const Regs entry = c.r;
    const bool good = rehearse(s, entry, c.args);
    c.r = entry;
    if (t_book.phase == Phase::Theirs) c.r.eax = pass(original_of(s.where), entry, c.args, s.stack_arguments);
    else if (good) s.run(c);
    else c.r.eax = pass(original, entry, c.args, s.stack_arguments);
    return good;
}
bool agree(const Subject& s, const Regs& r, bool tell) { return rehearse(s, r, nullptr, tell); }
} // namespace ijh::port::rehearsal
