#include "port/media_trial.h"
#include "core/log.h"
#include "port/media.h"
#include "port/media_calls.h"
#include "port/media_keyboard.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <format>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <utility>

namespace ijh::port {
namespace trial {
using namespace guest;
namespace {
using Random = std::mt19937;
using Places = std::vector<Function::Output>;
// What something outside is asked with: the stack arguments of an import; eax, edx, ebx, ecx, esi and then the stack for a function of the game.
using Values = const uint32_t*;
enum Register { Eax, Edx, Ebx, Ecx, Esi, Stack };

enum class How : uint8_t {
    Done,                                 // must be asked by both, in the same order
    Question,                             // changes nothing, so ours may leave it out
    Later,                                // memory that is given back: only at the end, because our version still has to read it
    Aside,                                // not compared: what our version does not do or not in the same way
};
struct Tap {
    addr where;                           // a function of the game, or a place in the import table
    const char* name;
    uint8_t stack;                        // arguments there
    How how = How::Done;
    uint8_t prologue = 0;                 // of a function
    std::string (*tell)(Values) = nullptr;
    uint32_t (*invent)(Random&, Values) = nullptr;               // an answer; 0 without it
    void (*fills)(Values, uint32_t result, Places&) = nullptr;   // memory outside of the program's data that it writes
    bool gives_memory = false;            // the result
    bool changes_data = false;            // of the program
    bool callee_pops = true;
};
constexpr addr kImports = 0x43f000, kImportsEnd = 0x441000;
bool is_import(addr a) { return a >= kImports && a < kImportsEnd; }

std::string hex(uint32_t v) { return std::format(" {:#x}", v); }
std::string quoted(addr text) { return std::format(" \"{}\"", text ? ptr<const char>(text) : ""); }
std::string contents(addr at, uint32_t bytes) {
    uint64_t h = 1469598103934665603u;
    for (uint32_t k = 0; k < bytes; ++k) h = (h ^ ref<uint8_t>(at + k)) * 1099511628211u;
    return std::format(" {} bytes {:016x}", bytes, h);
}
template <int... N> std::string numbers(Values v) { return (hex(v[N]) + ...); }
uint32_t yes(Random&, Values) { return 1; }
uint32_t mostly(Random& r, Values) { return r() % 6 != 0; }
template <uint32_t N> uint32_t below(Random& r, Values) { return r() % N; }
uint32_t new_handle(Random& r, Values) { return r() % 12 ? 0x9000 + r() % 0x100 : 0; }
bool film_is_open();
// The original does not expect to be without memory for a film.
addr take_invented(Random& r, uint32_t bytes) { return r() % 16 || film_is_open() ? memory(bytes) : 0; }
void fill(Random& r, addr at, uint32_t bytes) { for (uint32_t k = 0; k < bytes; ++k) ref<uint8_t>(at + k) = uint8_t(r()); }

// ---- films ------------------------------------------------------------------------------------------------------------------
constexpr uint32_t kFilmBytes = 0x380;    // of the structure that the library shares with the program
void film(Values v, uint32_t, Places& out) { out.push_back({v[0], kFilmBytes}); }
uint32_t invent_film(Random& r, Values) {
    if (r() % 12 == 0) return 0;
    const addr f = memory(kFilmBytes);
    ref<uint32_t>(f + 4) = 1 + r() % 40; ref<uint32_t>(f + 8) = 1 + r() % 30; ref<uint32_t>(f + 12) = 1 + r() % 12;
    fill(r, f + 0x6c, 768);
    return f;
}
uint32_t invent_next_picture(Random& r, Values v) {
    if ((ref<uint32_t>(v[0] + 0x68) = r() % 3 == 0)) fill(r, v[0] + 0x6c, 768);
    return 0;
}
// The game's own picture of a film: its form, the heads of its rows and the colours, but not the pixels, which are the library's.
std::string film_picture(Values v) {
    const auto& p = ref<const medium::FilmPicture>(v[Esi]);
    std::string t = numbers<Eax, Ebx>(v) + std::format(" flags {:#x} type {} {}x{} at {} {} flags {} palette {:#x}", v[Ecx] & 0xffff, p.type, p.w, p.h, p.origin_x, p.origin_y, p.flags, p.palette);
    if (p.type != 4) return t;
    uint64_t heads = 0;
    for (uint32_t y = 0; y < p.h; ++y) heads = heads * 31 + ref<uint8_t>(p.pixels + y * (p.w + 3)) + ref<uint16_t>(p.pixels + y * (p.w + 3) + 1) * 256;
    return t + std::format(" bytes {} rows {:x} colours", p.bytes, heads) + contents(v[Edx], 512);
}
uint32_t invent_keys(Random& r, Values) {
    for (const uint8_t code : {0x39, 0x01, 0x1c}) if (r() % 3 == 0) medium::key_states()[code] = r() % 4 == 0 ? uint8_t(1 + r() % 3) : 0;
    return 1;
}

// ---- messages of the window ----------------------------------------------------------------------------------------------------
constexpr uint32_t kMessageBytes = 28;
std::string message(Values v) { return contents(v[0], kMessageBytes); }
uint32_t invent_message(Random& r, Values v) { if (r() % 2) return 0; fill(r, v[0], kMessageBytes); return 1; }

// ---- files -------------------------------------------------------------------------------------------------------------------
uint32_t invent_read(Random& r, Values v) {
    if (!v[Eax]) return 0;                                    // the original does not notice at first that there was no memory left
    fill(r, v[Eax], v[Edx] * v[Ebx]);
    if (v[Edx] == 2 && v[Ebx] == 1) ref<uint16_t>(v[Eax]) = v[Eax] >= 0x441000 && v[Eax] < 0x514000 ? uint16_t(1 + r() % 0x40) : uint16_t(r() % 30 ? 0x8888 : r()); // sizes and counts, or the mark before them
    if (v[Edx] == 4) ref<uint32_t>(v[Eax]) = r() % 30 ? 7 : r() % 10;                                                                                       // the version of a recording
    return r() % 60 ? v[Ebx] : 0;
}

struct FakeDevice;                        // DirectInput for the start of the keyboard
uint32_t invent_direct_input(Random& r, Values v);
uint32_t invent_end(Random&, Values);       // 0: something has come from the device, 1: the keyboard thread is to end

constexpr Tap kTaps[] = {
    // the game
    {0x40697c, "message", 8, How::Aside, 5, nullptr, nullptr, nullptr, false, false, false},
    {0x406a7c, "give up", 8, How::Done, 11, [](Values) { return std::string(); }, nullptr, nullptr, false, false, false},
    {0x4068b0, "ask", 0, How::Done, 9, [](Values v) { return quoted(v[Eax]); }, yes},
    {0x40b898, "take memory", 0, How::Done, 6, numbers<Eax>, [](Random& r, Values v) { return take_invented(r, v[Eax]); }, [](Values v, uint32_t p, Places& out) { out.push_back({p, v[Eax]}); }, true},
    {0x40b8f8, "give memory back", 0, How::Later, 6, [](Values v) { return hex(ref<addr>(v[Eax])); }, yes},
    {0x418750, "open a file", 0, How::Done, 5, [](Values v) { return quoted(v[Eax]) + quoted(v[Edx]); }, new_handle, [](Values v, uint32_t, Places& out) { out.push_back({v[Eax], uint32_t(std::strlen(ptr<char>(v[Eax]))) + 1}); }, false, true},
    {0x418b8c, "close a file", 0, How::Done, 7, numbers<Eax>, nullptr, nullptr, false, true},
    {0x418c00, "seek", 0, How::Done, 5, numbers<Eax, Edx, Ebx>, nullptr, nullptr, false, true},
    {0x418c58, "tell", 0, How::Done, 7, numbers<Eax>, below<100000>},
    {0x418c78, "read", 0, How::Done, 6, numbers<Ecx, Edx, Ebx>, invent_read, [](Values v, uint32_t, Places& out) { out.push_back({v[Eax], v[Edx] * v[Ebx]}); }, false, true},
    {0x418d08, "write", 0, How::Done, 5, [](Values v) { return numbers<Ecx, Edx, Ebx>(v) + contents(v[Eax], v[Edx] * v[Ebx]); }, [](Random&, Values v) { return v[Ebx]; }, nullptr, false, true},
    {0x4078ec, "forget archives", 0, How::Done, 10, nullptr, nullptr, nullptr, false, true}, {0x407918, "report archives", 0, How::Done, 5, nullptr, nullptr, nullptr, false, true},
    {0x418248, "start folders", 0, How::Done, 9, nullptr, nullptr, nullptr, false, true},
    {0x405990, "start copies", 0, How::Done, 8, nullptr, nullptr, nullptr, false, true}, {0x405a84, "end copies", 0, How::Done, 5, nullptr, nullptr, nullptr, false, true},
    {0x403fe0, "start pictures", 0, How::Done, 5, numbers<Eax, Edx>, nullptr, nullptr, false, true},
    {0x4072ec, "is there a folder", 0, How::Done, 8, [](Values v) { return quoted(v[Eax]); }, below<2>}, {0x40733c, "make a folder", 0, How::Done, 9, [](Values v) { return quoted(v[Eax]); }, mostly},
    {0x407688, "delete files", 0, How::Done, 7, [](Values v) { return quoted(v[Eax]); }},
    {0x42d17c, "lock the screen", 0, How::Done, 6, nullptr, nullptr, nullptr, false, true}, {0x42ee94, "unlock the screen", 0, How::Done, 5, nullptr, nullptr, nullptr, false, true},
    {0x42fea0, "draw a box", 1, How::Done, 5, [](Values v) { return numbers<Eax, Edx, Ebx, Ecx>(v) + hex(v[Stack] & 0xffff); }, nullptr, nullptr, false, true},
    {0x40120c, "draw a picture", 0, How::Done, 5, film_picture, nullptr, nullptr, false, true}, {0x42e77c, "show the screen", 0, How::Done, 5, nullptr, nullptr, nullptr, false, true},
    {0x40add4, "read the keyboard", 0, How::Done, 5, nullptr, invent_keys, nullptr, false, true},
    {0x434003, "start a thread", 2, How::Aside, 6, nullptr, yes}, {0x43401a, "end a thread", 0, How::Aside, 6},
    // Smacker
    {0x43f3e8, "open a film", 3, How::Done, 0, [](Values v) { return quoted(v[0]) + numbers<1, 2>(v); }, invent_film, [](Values, uint32_t f, Places& out) { out.push_back({f, kFilmBytes}); }},
    {0x43f3dc, "close a film", 1, How::Later, 0, numbers<0>},
    {0x43f3e0, "draw a film", 1, How::Done, 0, numbers<0>, [](Random& r, Values) { return uint32_t(r() % 10 == 0); }, film}, {0x43f3e4, "next picture", 1, How::Done, 0, numbers<0>, invent_next_picture, film},
    {0x43f3ec, "sound of films", 0, How::Aside}, {0x43f3f0, "sound for films", 1, How::Aside, 0, nullptr, mostly},
    {0x43f3f4, "target of a film", 7, How::Done, 0, numbers<0, 1, 2, 3, 4, 5, 6>}, {0x43f3f8, "volume of a film", 4, How::Done, 0, numbers<0, 1, 2, 3>}, {0x43f3fc, "wait for a film", 1, How::Done, 0, numbers<0>, below<2>},
    // Miles
    {0x43f498, "start sound", 0, How::Aside, 0, nullptr, yes}, {0x43f418, "sound preference", 1, How::Aside}, {0x43f46c, "set a sound preference", 2, How::Aside}, {0x43f414, "DirectSound", 3, How::Aside},
    {0x43f4a4, "open the sound device", 4, How::Done, 0, [](Values v) { return contents(v[3], 16); }, [](Random&, Values v) { ref<uint32_t>(v[0]) = 7; return 0u; }, [](Values v, uint32_t, Places& out) { out.push_back({v[0], 4}); }},
    {0x43f48c, "end sound", 0}, {0x43f468, "volume of all sounds", 2, How::Done, 0, numbers<0, 1>}, {0x43f420, "last error of the sound", 0, How::Question, 0, nullptr, [](Random&, Values) { static const addr none = guest::strdup("invented"); return none; }},
    {0x43f404, "new voice", 1, How::Done, 0, numbers<0>, new_handle}, {0x43f454, "free a voice", 1, How::Done, 0, numbers<0>}, {0x43f41c, "clear a voice", 1, How::Done, 0, numbers<0>},
    {0x43f474, "wave of a voice", 3, How::Done, 0, numbers<0, 1, 2>, [](Random& r, Values) { return uint32_t(r() % 12 != 0); }}, {0x43f47c, "rate of a voice", 2, How::Done, 0, numbers<0, 1>}, {0x43f480, "format of a voice", 3, How::Done, 0, numbers<0, 1, 2>},
    {0x43f470, "samples of a voice", 3, How::Done, 0, numbers<0, 1, 2>}, {0x43f484, "volume of a voice", 2, How::Done, 0, numbers<0, 1>}, {0x43f478, "repeats of a voice", 2, How::Done, 0, numbers<0, 1>},
    {0x43f460, "repeats left", 1, How::Question, 0, numbers<0>, below<5>}, {0x43f490, "start a voice", 1, How::Done, 0, numbers<0>}, {0x43f49c, "pause a voice", 1, How::Done, 0, numbers<0>},
    {0x43f45c, "resume a voice", 1, How::Done, 0, numbers<0>}, {0x43f408, "stop a voice", 1, How::Done, 0, numbers<0>},
    {0x43f464, "state of a voice", 1, How::Question, 0, numbers<0>, [](Random& r, Values) { return r() % 3 ? 4u : 1u << r() % 4; }},
    {0x43f40c, "read a wave", 2, How::Done, 0, [](Values v) { return quoted(v[0]) + hex(v[1]); }, [](Random& r, Values) { return take_invented(r, 64); }, [](Values, uint32_t p, Places& out) { out.push_back({p, p ? uint32_t(alloc_size(p)) : 0}); }, true},
    {0x43f410, "size of a file", 1, How::Question, 0, [](Values v) { return quoted(v[0]); }, below<300>},
    {0x43f428, "take memory for a wave", 1, How::Done, 0, numbers<0>, [](Random& r, Values v) { return take_invented(r, v[0]); }, [](Values v, uint32_t p, Places& out) { out.push_back({p, v[0]}); }, true},
    {0x43f42c, "give memory of a wave back", 1, How::Later, 0, numbers<0>},
    {0x43f450, "register the clock", 1, How::Done}, {0x43f488, "rate of the clock", 2, How::Done, 0, numbers<0, 1>}, {0x43f494, "start the clock", 1, How::Done, 0, numbers<0>}, {0x43f458, "end the clock", 1, How::Done, 0, numbers<0>},
    {0x43f434, "open the disc", 1, How::Done, 0, numbers<0>, new_handle}, {0x43f430, "close the disc", 1, How::Done, 0, numbers<0>}, {0x43f440, "state of the disc", 1, How::Question, 0, numbers<0>, [](Random& r, Values) { return uint32_t(r() % 12 ? 1 + r() % 3 : 0); }},
    {0x43f44c, "tracks of the disc", 1, How::Question, 0, numbers<0>, [](Random&, Values) { return 10u; }}, {0x43f444, "stop the disc", 1, How::Done, 0, numbers<0>}, {0x43f43c, "volume of the disc", 2, How::Done, 0, numbers<0, 1>},
    {0x43f448, "place of a track", 4, How::Question, 0, numbers<0, 1>, [](Random& r, Values v) { ref<uint32_t>(v[2]) = r(); ref<uint32_t>(v[3]) = r(); return 0u; }, [](Values v, uint32_t, Places& out) { out.push_back({v[2], 4}); out.push_back({v[3], 4}); }},
    {0x43f438, "play the disc", 3, How::Done, 0, numbers<0, 1, 2>},
    // Windows
    {0x43f3ac, "next message", 5, How::Done, 0, numbers<1, 2, 3, 4>, invent_message, [](Values v, uint32_t, Places& out) { out.push_back({v[0], kMessageBytes}); }}, {0x43f3d0, "translate a message", 1, How::Done, 0, message}, {0x43f388, "dispatch a message", 1, How::Done, 0, message, nullptr, nullptr, false, true},
    {0x43f390, "state of a key", 1, How::Question, 0, numbers<0>, below<2>},
    {0x43f558, "read a setting", 4, How::Question, 0, [](Values v) { return quoted(v[0]) + quoted(v[1]) + hex(v[2]) + quoted(v[3]); }, [](Random& r, Values) { return uint32_t(r() % 5 == 0); }},
    {0x43f624, "write a setting", 4, How::Done, 0, [](Values v) { return quoted(v[0]) + quoted(v[1]) + quoted(v[2]) + quoted(v[3]); }},
    {0x43f634, "open DirectInput", 4, How::Aside, 0, nullptr, invent_direct_input, [](Values v, uint32_t, Places& out) { out.push_back({v[2], 4}); }},
    {0x43f4c0, "new mutex", 3, How::Aside, 0, nullptr, [](Random& r, Values v) { return v[2] && r() % 4 == 0 ? 0u : 0xa000u; }}, {0x43f53c, "last error", 0, How::Aside, 0, nullptr, [](Random& r, Values) { return r() % 2 ? 183u : 0u; }},
    {0x43f4b8, "new event", 4, How::Aside, 0, nullptr, yes}, {0x43f4c4, "new semaphore", 4, How::Aside, 0, nullptr, yes}, {0x43f4ac, "close a handle", 1, How::Aside, 0, nullptr, yes},
    {0x43f5d0, "set an event", 1, How::Aside, 0, nullptr, yes}, {0x43f5b0, "reset an event", 1, How::Aside, 0, nullptr, yes}, {0x43f5a4, "leave a mutex", 1, How::Aside, 0, nullptr, yes}, {0x43f5a8, "leave a semaphore", 3, How::Aside, 0, nullptr, yes},
    {0x43f614, "wait", 2, How::Aside}, {0x43f610, "wait for several", 4, How::Aside, 0, nullptr, invent_end},
    {0x43f584, "new section", 1, How::Aside}, {0x43f4cc, "delete a section", 1, How::Aside}, {0x43f4d8, "enter a section", 1, How::Aside}, {0x43f588, "leave a section", 1, How::Aside},
    {0x43f518, "this process", 0, How::Aside}, {0x43f5e0, "size of the process", 3, How::Aside, 0, nullptr, yes}, {0x43f58c, "load a library", 1, How::Aside, 0, nullptr, [](Random&, Values) { return 0x100u; }}, {0x43f4fc, "free a library", 1, How::Aside, 0, nullptr, yes},
    {0x43f3a4, "text of a library", 4, How::Aside, 0, nullptr, [](Random&, Values v) { std::strcpy(ptr<char>(v[2]), "3.6F"); return 4u; }},
    {0x43f39c, "is there a window", 1, How::Aside, 0, nullptr, yes}, {0x43f3c0, "focus", 1, How::Aside}, {0x43f3b8, "active window", 1, How::Aside},
};

// ---- what is written down -------------------------------------------------------------------------------------------------------
struct Range { addr from, to; };
constexpr addr kData = 0x441000, kDataEnd = 0x514000;
constexpr Range kClock{0x50e8d4, 0x50e8dc};
using State = std::vector<uint8_t>;
State save() { return State(ptr<uint8_t>(kData), ptr<uint8_t>(kDataEnd)); }
// Calls f(first, last) for places in which the program's data differs from `other`.
template <class F> void differences(const State& other, F f) {
    constexpr size_t kBlock = 256;
    const uint8_t* const now = ptr<uint8_t>(kData);
    for (size_t k = 0; k < other.size(); k += kBlock)
        if (const size_t n = std::min(kBlock, other.size() - k); std::memcmp(now + k, &other[k], n) != 0)
            for (size_t i = k; i < k + n; ++i) if (now[i] != other[i]) f(kData + addr(i));
}
struct Change { addr where; uint8_t value; };
struct Record {
    const Tap* tap;
    std::string text;
    uint32_t result = 0;
    std::vector<std::vector<uint8_t>> filled{};
    std::vector<Change> changes{};
};
struct Block { addr at; uint32_t bytes; std::vector<uint8_t> after; };
struct Session {                          // one function that is compared
    Session* outer;
    Random* random;                       // for invented situations; nothing is really done then
    std::vector<Record> records{};
    std::map<const Tap*, Record> aside{}; // the last answer of each
    std::vector<Block> blocks{};          // of memory that it has taken
    std::set<addr> foreign{};             // of these, those that something outside writes to
    std::vector<std::function<void()>> later{}; // only of the outermost
    size_t next = 0;                      // for our version
    std::string trouble{};
};
thread_local Session* t_recording = nullptr;  // the original runs
thread_local Session* t_paper = nullptr;      // our version runs
thread_local Random* t_invention = nullptr;   // the next comparison is of an invented situation
thread_local std::vector<addr> t_invented_memory;
std::map<addr, addr> g_real;              // what a tap leads to
FakeDevice* g_device = nullptr;

struct Lost {};                           // our version has asked for something else
struct Ended {};                          // the program has given up

bool film_is_open() { return std::ranges::any_of(t_recording->records, [](const Record& r) { return r.tap->where == 0x43f3e8 && r.result; }); }
const Tap* tap_at(addr where) {
    static const auto all = [] { std::map<addr, const Tap*> m; for (const Tap& t : kTaps) m[t.where] = &t; return m; }();
    const auto it = all.find(where);
    return it == all.end() ? nullptr : it->second;
}
std::string describe(const Tap& t, Values v) { return t.name + (t.tell ? t.tell(v) : std::string()); }
constexpr addr kGiveMemoryBack = 0x40b8f8, kSetFilmTarget = 0x43f3f4;

// While the original runs.
uint32_t record(const Tap& t, Values v, const std::function<uint32_t()>& really) {
    Session& s = *t_recording;
    Record r{&t, t.how == How::Aside ? std::string() : describe(t, v)};
    if (t.how == How::Later) {
        r.result = 1;
        Session* root = &s;
        while (root->outer) root = root->outer;
        if (t.where == kGiveMemoryBack) {                     // the cell with the address may be a variable that is gone by then
            const addr memory = std::exchange(ref<addr>(v[Eax]), 0);
            if (!s.random) root->later.push_back([memory] {
                static const addr cell = alloc(4);
                ref<addr>(cell) = memory;
                Regs regs{};
                regs.eax = cell;
                call_with(g_real[kGiveMemoryBack], regs);
            });
        } else if (!s.random) root->later.push_back([real = g_real[t.where], a = v[0]] { guest::call(real, {a}); });
    } else if (s.random) r.result = t.invent ? t.invent(*s.random, v) : 0;
    else {
        const State before = t.changes_data ? save() : State();
        t_recording = nullptr;                                // what it does inside is its own affair
        r.result = really();
        t_recording = &s;
        if (t.changes_data) differences(before, [&](addr a) { if (!written_by_others(a)) r.changes.push_back({a, ref<uint8_t>(a)}); });
    }
    Places filled;
    if (t.fills && (r.result || !t.gives_memory)) t.fills(v, r.result, filled);
    std::erase_if(filled, [](const Function::Output& p) { return !p.where; });
    for (const auto& p : filled) r.filled.emplace_back(ptr<uint8_t>(p.where), ptr<uint8_t>(p.where) + p.bytes);
    // In an invented situation the data that such an answer changes was changed by `invent`.
    if (s.random && t.where == 0x40add4) for (const uint8_t code : {0x39, 0x01, 0x1c}) r.changes.push_back({to_guest(medium::key_states() + code), medium::key_states()[code]});
    for (Session* k = &s; k; k = k->outer) {
        if (t.how == How::Aside) { k->aside.insert_or_assign(&t, r); continue; }
        if (t.gives_memory && r.result) k->blocks.push_back({r.result, filled.front().bytes, {}});
        if (t.where == kSetFilmTarget) k->foreign.insert(v[5]);
        k->records.push_back(r);
    }
    return r.result;
}
void repeat(const Record& r, Values v) {
    Places filled;
    if (r.tap->fills && (r.result || !r.tap->gives_memory)) r.tap->fills(v, r.result, filled);
    std::erase_if(filled, [](const Function::Output& p) { return !p.where; });
    for (size_t k = 0; k < std::min(filled.size(), r.filled.size()); ++k)
        std::memcpy(ptr(filled[k].where), r.filled[k].data(), std::min<size_t>(filled[k].bytes, r.filled[k].size()));
    for (const Change& c : r.changes) ref<uint8_t>(c.where) = c.value;
}
// While our version runs: the answer that the original has got.
uint32_t answer(addr where, Values v) {
    Session& s = *t_paper;
    const Tap* const t = tap_at(where);
    if (!t) { s.trouble = std::format("asks for {:#x}, which the comparison does not know", where); throw Lost(); }
    if (t->how == How::Aside) {
        const auto it = s.aside.find(t);
        if (it == s.aside.end()) return 0;
        repeat(it->second, v);
        return it->second.result;
    }
    const std::string text = describe(*t, v);
    while (s.next < s.records.size() && s.records[s.next].text != text && s.records[s.next].tap->how == How::Question) ++s.next;
    if (s.next == s.records.size() || s.records[s.next].text != text) {
        s.trouble = std::format("request {}: \"{}\" instead of \"{}\"", s.next, text, s.next < s.records.size() ? s.records[s.next].text : "(nothing)");
        throw Lost();
    }
    const Record& r = s.records[s.next++];
    if (where == 0x406a7c) throw Ended();
    if (where == kGiveMemoryBack) ref<addr>(v[Eax]) = 0;
    repeat(r, v);
    return r.result;
}

void on_tap(Call& c) {
    const Tap& t = *std::ranges::find(kTaps, c.name, &Tap::name);
    const addr real = g_real[t.where];
    const auto stack = [&](auto f) {
        const uint32_t* a = c.args;
        switch (t.stack) {
        case 0: return f(std::initializer_list<uint32_t>{});
        case 1: return f({a[0]});
        case 2: return f({a[0], a[1]});
        case 3: return f({a[0], a[1], a[2]});
        case 4: return f({a[0], a[1], a[2], a[3]});
        case 5: return f({a[0], a[1], a[2], a[3], a[4]});
        case 7: return f({a[0], a[1], a[2], a[3], a[4], a[5], a[6]});
        default: return f({a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]});
        }
    };
    const std::function<uint32_t()> really = [&] { return stack([&](std::initializer_list<uint32_t> a) { return call_with(real, c.r, a); }); };
    if (!t_recording) { c.r.eax = really(); return; }
    if (is_import(t.where)) { c.r.eax = record(t, c.args, really); return; }
    uint32_t v[Stack + 8] = {c.r.eax, c.r.edx, c.r.ebx, c.r.ecx, c.r.esi};
    std::copy_n(c.args, t.stack, v + Stack);
    c.r.eax = record(t, v, really);
}
void install() {
    static std::once_flag once;
    std::call_once(once, [] {
        for (const Tap& t : kTaps) {
            g_real[t.where] = 0;
            const uint32_t pops = t.callee_pops ? t.stack * 4u : 0;
            if (is_import(t.where)) g_real[t.where] = std::exchange(ref<addr>(t.where), make_thunk(t.name, &on_tap, pops));
            else g_real[t.where] = hook(t.where, t.name, &on_tap, pops, t.prologue);
        }
    });
}

// ---- comparing --------------------------------------------------------------------------------------------------------------------
// Values by which only the original's threads, devices and libraries find each other.
constexpr Range kDevices[] = {
    {0x4467d4, 0x4467e8}, {0x468b48, 0x468b50}, {0x468ed4, 0x468edc}, {0x468ef1, 0x4691f4}, {0x469300, 0x469318}, {0x447040, 0x447044}, {0x512a14, 0x512a18}, {0x5129b0, 0x5129c8}, {0x5129d0, 0x5129d4},
    {0x5129e0, 0x5129e8}, {0x5129f0, 0x512a00}, {0x447034, 0x447038}, {0x448760, 0x448764}, {0x513038, 0x513040}, {0x513030, 0x513038}, {0x50e8a0, 0x50e8a4}, {0x50e8a8, 0x50e8b8}, {0x50e8c8, 0x50e8d0}, {0x50e8dc, 0x50e8e0},
};
// The data of the C library, behind the last variable of the program. It changes when the first thread is started; ours starts none.
constexpr Range kLibrary{0x448764, 0x448fd0};
constexpr Range kFreeMemory{0x469348, 0x469350};               // counted when memory is really taken or given back
constexpr Range kSharing[] = {{0x447024, 0x447030}, {0x5129c8, 0x5129d0}}; // is compared only for the functions that are about it
constexpr Range kKeyboard{0x40a194, 0x40b770}, kKeyboardData{0x468a40, 0x4692f4}; // also written by the keyboard thread, but not while the lock is held
bool within(const Range& r, addr a) { return a >= r.from && a < r.to; }
bool beyond_control(const Function& f, addr a) { return written_by_others(a) && !(within(kKeyboard, f.where) && within(kKeyboardData, a)); }
bool left_out(const Function& f, addr a) {
    if (within(kClock, a) || std::ranges::any_of(kDevices, [&](const Range& r) { return within(r, a); })) return true;
    if (within(kLibrary, a)) return true;
    if (within(kFreeMemory, a)) return f.where != 0x40b770;
    const bool about_sharing = f.where >= 0x42c300 && f.where < 0x42d0d0;
    if (!about_sharing && std::ranges::any_of(kSharing, [&](const Range& r) { return within(r, a); })) return true;
    return beyond_control(f, a);
}
void restore(const State& from, const Function& f) {
    differences(from, [&](addr a) { if (!within(kClock, a) && !within(kLibrary, a) && !beyond_control(f, a)) ref<uint8_t>(a) = from[a - kData]; });
}
struct Saved { Function::Output at; std::vector<uint8_t> bytes; };
std::vector<Saved> keep(const Places& places) {
    std::vector<Saved> v;
    for (const auto& p : places) if (p.where && p.bytes) v.push_back({p, {ptr<uint8_t>(p.where), ptr<uint8_t>(p.where) + p.bytes}});
    return v;
}
void put_back(const std::vector<Saved>& v) { for (const Saved& s : v) std::ranges::copy(s.bytes, ptr<uint8_t>(s.at.where)); }

uint32_t run(addr original, const Function& f, const Call& c) {
    switch (f.stack_arguments) {
    case 0: return call_with(original, c.r);
    case 1: return call_with(original, c.r, {c.args[0]});
    default: return call_with(original, c.r, {c.args[0], c.args[1]});
    }
}
const Function& function_named(const char* name) { return *std::ranges::find(media(), std::string_view(name), [](const Function& f) { return std::string_view(f.name); }); }

// Runs both from the present state and leaves what the original has made of it.
bool compare(const Function& f, Call& c, addr original, Random* random, const std::function<void()>& between = {}) {
    Session s{t_recording, random || !t_recording ? random : t_recording->random};
    const Regs entry = c.r;
    const std::vector<uint32_t> arguments(c.args, c.args + f.stack_arguments);
    Places places;
    if (f.outputs) f.outputs(c, places);
    const auto places_before = keep(places);
    const State before = save();

    t_recording = &s;
    const uint32_t expected = run(original, f, c);
    t_recording = s.outer;
    if (between) between();
    const State after = save();
    const auto places_after = keep(places);
    for (Block& b : s.blocks) b.after.assign(ptr<uint8_t>(b.at), ptr<uint8_t>(b.at) + b.bytes);

    restore(before, f);
    put_back(places_before);
    Regs regs = entry;
    std::vector<uint32_t> ours(arguments);
    Call mine{regs, ours.data(), c.name};
    bool ended = false;
    {
        const Rehearsal rehearsal;
        Session* const recording = std::exchange(t_recording, nullptr);
        Session* const paper = std::exchange(t_paper, &s);
        try { f.run(mine); }
        catch (const Lost&) {}
        catch (const Ended&) { ended = true; }
        t_paper = paper;
        t_recording = recording;
    }
    std::string why = s.trouble;
    if (why.empty() && !ended) {
        while (s.next < s.records.size() && s.records[s.next].tap->how == How::Question) ++s.next;
        if (s.next < s.records.size()) why = std::format("request {}: nothing instead of \"{}\"", s.next, s.records[s.next].text);
        if ((mine.r.eax ^ expected) & f.result) why += std::format(" result {:#x} instead of {:#x}", mine.r.eax, expected);
        int count = 0;
        differences(after, [&](addr a) { if (!left_out(f, a) && count++ < 6) why += std::format(" {:#x}: {:02x} instead of {:02x}", a, ref<uint8_t>(a), after[a - kData]); });
        for (const Saved& p : places_after)
            for (uint32_t k = 0; k < p.at.bytes; ++k)
                if (const uint8_t v = ref<uint8_t>(p.at.where + k); v != p.bytes[k] && count++ < 6) why += std::format(" memory {:#x}+{:#x}: {:02x} instead of {:02x}", p.at.where, k, v, p.bytes[k]);
        for (const Block& b : s.blocks) if (!s.foreign.contains(b.at))
            for (uint32_t k = 0; k < b.bytes; ++k)
                if (const uint8_t v = ref<uint8_t>(b.at + k); v != b.after[k] && count++ < 6) why += std::format(" new block of {} bytes+{:#x}: {:02x} instead of {:02x}", b.bytes, k, v, b.after[k]);
    }
    restore(after, f);
    put_back(places_after);
    for (const Block& b : s.blocks) std::ranges::copy(b.after, ptr<uint8_t>(b.at));
    if (!s.outer) for (const auto& really : s.later) really();
    c.r = entry;
    c.r.eax = expected;
    static std::atomic<int> told{0};
    if (!why.empty() && told++ < 40) log::error(log::Cat::Simulation, "{} ({:#x}) differs{}: {}", f.name, f.where, s.random ? " in an invented situation" : "", why);
    return why.empty();
}
bool compare_invented(const Function& f, Call& c, addr original, Random& random) {
    const State real = save();
    const Regs entry = c.r;
    f.vary_call(random, c);
    const bool equal = compare(f, c, original, &random);
    differences(real, [&](addr a) { if (!within(kClock, a)) ref<uint8_t>(a) = real[a - kData]; });
    for (const addr a : t_invented_memory) guest::free(a);
    t_invented_memory.clear();
    c.r = entry;
    return equal;
}
// Calls every function with invented situations, as the game would: so they are counted like other calls.
void try_all() {
    Random random(1998);
    for (const Function& f : media()) if (f.vary_call) for (int n = 0; n < f.variations; ++n) {
        t_invention = &random;
        if (f.stack_arguments) call_with(f.where, Regs{}, {0});
        else call_with(f.where, Regs{});
    }
    t_invention = nullptr;
}

// ---- the keyboard thread ------------------------------------------------------------------------------------------------------------
constexpr uint32_t kLost = 0x8007001e, kNotAcquired = 0x8007000c;
constexpr addr kLock = 0x4467d8, kDevice = 0x4467d4;
struct Event { uint32_t offset, data, time, sequence; };
struct Batch { uint32_t result; std::vector<Event> events; std::array<uint8_t, 256> down; }; // down: when the device was lost
struct FakeDevice {                       // tells the original what has been invented
    addr object = 0;
    std::vector<Batch> batches{};
    size_t next = 0;
    std::array<uint8_t, 256> held{};
    std::optional<std::array<uint8_t, 256>> asked{};
};
uint32_t device_good(ComObject*) { return 0; }
uint32_t device_good1(ComObject*, uint32_t) { return 0; }
uint32_t device_good2(ComObject*, uint32_t, uint32_t) { return 0; }
uint32_t device_state(ComObject*, uint32_t size, uint8_t* to) {
    std::copy_n(g_device->held.begin(), std::min<size_t>(size, 256), to);
    g_device->asked = g_device->held;
    return 0;
}
uint32_t device_events(ComObject*, uint32_t, Event* to, uint32_t* count, uint32_t) {
    if (g_device->next == g_device->batches.size()) { *count = 0; return 0; }
    const Batch& b = g_device->batches[g_device->next++];
    g_device->held = b.down;
    *count = uint32_t(std::ranges::copy(b.events, to).out - to);
    return b.result;
}
uint32_t create_device(ComObject*, uint32_t, addr* to, uint32_t) { *to = g_device->object; return 0; }
void prepare_device() {
    if (g_device) return;
    g_device = new FakeDevice;            // for as long as the program runs
    std::vector<addr> methods(26, stdcall_thunk<device_good>("good"));
    methods[0x0c / 4] = stdcall_thunk<create_device>("create a device"); // as DirectInput itself; a device has another method there, which is not used
    methods[0x18 / 4] = methods[0x34 / 4] = stdcall_thunk<device_good2>("good");
    methods[0x2c / 4] = methods[0x30 / 4] = stdcall_thunk<device_good1>("good");
    methods[0x24 / 4] = stdcall_thunk<device_state>("invented state");
    methods[0x28 / 4] = stdcall_thunk<device_events>("invented events");
    g_device->object = make_com_object(make_vtable(methods), nullptr);
}
uint32_t invent_direct_input(Random& r, Values v) {
    prepare_device();
    for (uint8_t& k : g_device->held) k = r() % 8 ? 0 : 0x80;
    ref<addr>(v[2]) = g_device->object;
    return 0;
}

uint32_t invent_end(Random&, Values) { return g_device->next == g_device->batches.size(); }
// Both get the same events, among them more than the queue can hold and a lost device.
bool keyboard_thread_agrees() {
    const Function& f = function_named("keyboard thread");
    const addr original = original_of(f.where);
    Random random(1998);
    prepare_device();
    bool equal = true;
    const auto chance = [&](uint32_t n) { return uint32_t(random()) % n; };
    for (int n = 0; n < 2000 && equal; ++n) {
        const State real = save();
        for (int k = 0; k < 128; ++k) medium::keys::held()[k] = chance(3) ? 0 : uint8_t(chance(4));
        medium::keys::queue_size() = uint16_t(chance(3) ? chance(20) : 240 + chance(17));
        ref<addr>(kDevice) = g_device->object;
        g_device->batches.clear();
        g_device->next = 0;
        for (uint32_t k = 1 + chance(5); k; --k) {
            Batch b{chance(4) ? chance(2) : chance(2) ? kLost : kNotAcquired, {}, {}};
            for (uint8_t& d : b.down) d = chance(6) ? 0 : 0x80;
            if (b.result < 2) for (uint32_t e = chance(17); e; --e) b.events.push_back({chance(256), chance(2) * 0x80, 0, 0});
            g_device->batches.push_back(std::move(b));
        }
        const State before = save();
        Session s{nullptr, &random};
        t_recording = &s;
        call(original, {0});
        t_recording = nullptr;
        const State after = save();
        differences(before, [&](addr a) { if (!within(kClock, a)) ref<uint8_t>(a) = before[a - kData]; });
        for (const Batch& b : g_device->batches) {
            if (b.result < 2) for (const Event& e : b.events) medium::keys::change({uint8_t(e.offset), (e.data & 0x80) != 0});
            else medium::keys::catch_up(b.down);
        }
        differences(after, [&](addr a) {
            if (left_out(f, a) || !equal) return;
            equal = false;
            log::error(log::Cat::Simulation, "keyboard thread differs in case {}: {:#x}: {:02x} instead of {:02x}", n, a, ref<uint8_t>(a), after[a - kData]);
        });
        differences(real, [&](addr a) { if (!within(kClock, a)) ref<uint8_t>(a) = real[a - kData]; });
    }
    return equal;
}
bool lock_keyboard() { return ref<uint32_t>(kLock) && call(g_real[0x43f614], {ref<uint32_t>(kLock), 0xffffffff}) == 0; }
void unlock_keyboard() {
    call(g_real[0x43f5a4], {ref<uint32_t>(kLock)});
    // Where the game reads the keyboard in a loop without a pause, its thread would never get the lock: comparing takes nearly all of the time.
    std::this_thread::sleep_for(std::chrono::microseconds(200));
}
} // namespace

addr memory(uint32_t bytes) { t_invented_memory.push_back(alloc(std::max(bytes, 1u))); return t_invented_memory.back(); }
bool on_paper() { return t_paper; }
std::array<uint8_t, 256> held_keys() {
    return g_device->asked.value_or(std::array<uint8_t, 256>{});
}

bool prove(Call& c, addr original) {
    install();
    const Function& f = function_named(c.name);
    if (Random* const random = std::exchange(t_invention, nullptr)) return compare_invented(f, c, original, *random);
    const bool has_lock = within(kKeyboard, f.where) && f.where != 0x40ad50 && lock_keyboard();
    const bool equal = compare(f, c, original, nullptr);
    if (has_lock) unlock_keyboard();
    return equal;
}
bool pass(Call& c, addr original) { c.r.eax = run(original, function_named(c.name), c); return true; }
bool pass_keyboard_thread(Call& c, addr original) {
    if (t_recording) { c.r.eax = run(original, function_named(c.name), c); return true; }
    c.r.eax = call(original, {c.args[0]}); // it does not come back
    return true;
}
bool prove_keyboard_start(Call& c, addr original) {
    install();
    const Function& f = function_named(c.name);
    if (Random* const random = std::exchange(t_invention, nullptr)) {
        prepare_device();
        ref<int32_t>(0x447024) = 0;                           // DirectInput is opened for it
        ref<uint32_t>(kDevice) = 0;
        g_device->asked.reset();
        return compare_invented(f, c, original, *random);
    }
    try_all();
    const bool thread_agrees = keyboard_thread_agrees();
    bool has_lock = false;
    const bool equal = compare(f, c, original, nullptr, [&] {
        has_lock = lock_keyboard();
        g_device->asked.emplace();
        std::copy_n(ptr<uint8_t>(0x4690f4), 256, g_device->asked->begin()); // where the original has put them
    });
    if (has_lock) unlock_keyboard();
    return equal && thread_agrees;
}
bool prove_clock_start(Call& c, addr original) {
    install();
    const Function &f = function_named(c.name), &ticks = function_named("tick of the clock"), &reads = function_named("read the clock");
    bool equal = true;
    for (const uint32_t now : {0u, 71u, 0xffffffffu}) {       // before the clock runs
        uint32_t argument = 0;
        Regs regs{};
        Call tick{regs, &argument, ticks.name};
        ref<uint32_t>(0x50e8c8) = 0x427690;                   // an empty function, which the start sets
        ref<uint32_t>(0x50e8d8) = 0;
        ref<uint32_t>(0x50e8d4) = now;
        call(original_of(ticks.where), {0});
        const uint32_t after = ref<uint32_t>(0x50e8d4), read = call(original_of(reads.where));
        ref<uint32_t>(0x50e8d4) = now;
        ticks.run(tick);
        reads.run(tick);
        equal = equal && ref<uint32_t>(0x50e8d4) == after && regs.eax == read;
    }
    ref<uint32_t>(0x50e8d4) = 0;
    return compare(f, c, original, nullptr) && equal;
}
} // namespace trial

namespace medium {
uint32_t call(addr function, const Registers& r, std::initializer_list<uint32_t> stack) {
    if (!trial::t_paper) return guest::call_with(function, r, stack);
    uint32_t v[trial::Stack + 8] = {r.eax, r.edx, r.ebx, r.ecx, r.esi};
    std::ranges::copy(stack, v + trial::Stack);
    return trial::answer(function, v);
}
uint32_t imported(addr entry, std::initializer_list<uint32_t> arguments) {
    return trial::t_paper ? trial::answer(entry, arguments.begin()) : guest::call(ref<addr>(entry), arguments);
}
addr take_memory(uint32_t bytes) { return call(0x40b898, {.eax = bytes}); }
void give_back(addr& memory) { // through a cell of the guest, because the address may be a variable of ours
    const engine::Shared<addr> cell(memory);
    call(0x40b8f8, {.eax = cell.at()});
    memory = *cell;
}
void give_up(std::string_view why) {
    const engine::Scratch format(4), text(uint32_t(why.size()) + 1);
    std::strcpy(ptr<char>(format.at()), "%s");
    std::ranges::copy(why, ptr<char>(text.at()));
    ptr<char>(text.at())[why.size()] = 0;
    call(0x406a7c, {}, {format.at(), text.at()});
}
} // namespace medium
} // namespace ijh::port
