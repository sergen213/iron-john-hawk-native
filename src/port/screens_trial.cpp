// Comparison of the functions that show pictures, wait for keys and play sounds: rehearsals with invented answers (script_rehearsal.h).
#include "port/screens.h"
#include "port/screens_watch.h"
#include <cstring>
#include <format>
#include <iterator>
#include <set>
#include <utility>
#include <vector>

namespace ijh::port::screen {
using namespace guest;
using rehearsal::Answer;
using rehearsal::Effect;
using rehearsal::Gives;
using enum rehearsal::Read;
namespace {
constexpr addr kData = 0x441000, kDataEnd = 0x514000, kBlock = 0x100;
class Data {                              // of the program
public:
    Data() : bytes_(ptr<uint8_t>(kData), ptr<uint8_t>(kDataEnd)) {}
    void restore() const {
        for (addr b = kData; b < kDataEnd; b += kBlock) {
            const uint8_t* const old = &bytes_[b - kData];
            if (std::memcmp(ptr(b), old, kBlock) == 0) continue;
            for (addr a = b; a < b + kBlock; ++a) if (ref<uint8_t>(a) != old[a - b] && !written_by_others(a)) ref<uint8_t>(a) = old[a - b];
        }
    }
private:
    std::vector<uint8_t> bytes_;
};

// ---- what else than the scripts' effects happens around menus ----------------------------------------------------------------------------------------------
constexpr addr kKeys = 0x468dd0;          // one byte for each key of the keyboard, not 0 while it is down
constexpr uint8_t kUsedKeys[] = {0x01, 0x1c, 0x39, 0x48, 0x4b, 0x4d, 0x50, 0x10, 0x18, 0x26, 0x2e, 0x31};
void move_pointer(uint32_t chance) {
    ref<int16_t>(0x4693c4) = int16_t(chance % 660); ref<int16_t>(0x4693c0) = int16_t((chance >> 10) % 410);
    ref<uint16_t>(0x4693c2) = (chance >> 20) % 3 == 0;
}
uint32_t press_keys(const Regs&, uint32_t chance) { // each time some are pressed or let go, most often none are down
    for (const uint8_t k : kUsedKeys) ref<uint8_t>(kKeys + k) = 0;
    if (chance % 3 == 0) ref<uint8_t>(kKeys + kUsedKeys[(chance >> 4) % std::size(kUsedKeys)]) = 1;
    return 0;
}
uint32_t read_pointer(const Regs&, uint32_t chance) { move_pointer(chance); return 0; }
uint32_t show_pointer(const Regs&, uint32_t chance) {
    move_pointer(chance);
    ref<int32_t>(0x46938c) = ref<int16_t>(0x4693c4); ref<int32_t>(0x469388) = ref<int16_t>(0x4693c0);
    return 0;
}
bool g_key_waits = false;                 // the next question for a key then gets one
uint32_t has_typed(const Regs&, uint32_t chance) { return g_key_waits = chance % 4 != 0; }
uint32_t type(const Regs& r, uint32_t chance) {
    constexpr uint8_t kEditing[] = {0x0e, 0x47, 0x4b, 0x4d, 0x4f, 0x53, 0x1c};
    if (!std::exchange(g_key_waits, false) && chance % 5 == 0) return 0;
    const bool edits = chance >> 3 & 1;
    if (r.edx) ref<uint8_t>(r.edx) = uint8_t(edits ? chance >> 8 & 0x1f : chance >> 8);
    if (r.ebx) ref<uint8_t>(r.ebx) = edits ? kEditing[(chance >> 16) % std::size(kEditing)] : uint8_t(0x10 + (chance >> 16) % 9);
    return 1;
}
uint32_t mostly(const Regs&, uint32_t chance) { return chance % 8 != 0; }
uint32_t load_picture(const Regs& r, uint32_t chance) {
    auto& s = ref<Surface>(r.edx);
    s = {.type = 1, .w = 40 + chance % 200, .h = 10 + chance % 90, .origin_x = 0, .origin_y = 0, .flags = chance >> 9 & 1, .unused = {}, .bytes = chance, .pixels = chance >> 12, .palette = 0};
    return 1;
}
uint32_t choose(const Regs&, uint32_t chance) {
    ref<int32_t>(0x445ffc) = int32_t(chance >> 8 & 15);        // the marked entry
    return chance % 10;
}
uint32_t list_games(const Regs& r, uint32_t chance) {
    for (uint32_t n = 0; n < r.edx; ++n) {
        auto& g = ref<SavedGame>(r.eax + n * addr(sizeof(SavedGame)));
        g = {};
        g.used = chance >> n & 1;
        g.length = uint16_t(g.name[0] ? 1 : 0);
        for (uint32_t k = 0; k < (chance >> 8) % 9; ++k) g.name[k] = char('A' + n + k);
        g.picture.w = chance; g.picture.pixels = chance >> 2;
    }
    return 0;
}
uint32_t choose_game(const Regs& r, uint32_t chance) { ref<uint32_t>(r.edx) = chance >> 4 & 7; return chance % 3 != 0; }
uint32_t read_file(const Regs& r, uint32_t chance) {
    for (uint32_t n = 0; n < r.edx * r.ebx; ++n) ptr<uint8_t>(r.eax)[n] = uint8_t(chance % 3 ? 0xee : chance >> n % 24);
    return chance % 7 ? r.ebx : 0;
}
uint32_t get_character(const Regs&, uint32_t chance) {
    // Every line of the only text that is read ends with both. With \n alone the original finds a \r that an earlier line has left behind.
    static bool ends = false;
    constexpr char kText[] = {'\r', ' ', 'x', 'y'};
    const char c = ends ? '\n' : kText[chance % sizeof kText];
    ends = c == '\r';
    return uint8_t(c);
}
uint32_t write_file(const Regs& r, uint32_t chance) {
    std::string bytes;
    for (uint32_t n = 0; n < r.edx * r.ebx; ++n) bytes += std::format("{:02x}", ptr<uint8_t>(r.eax)[n]);
    rehearsal::note(bytes);
    return chance % 7 ? r.ebx : 0;
}
uint32_t next_step(const Regs&, uint32_t chance) { press_keys({}, chance); return chance % 5 == 0; }
constexpr Effect kEffects[] = {
    {.where = 0x40add4, .name = "read the keys", .invent = press_keys},
    {.where = 0x40bd8c, .name = "read the mouse", .invent = read_pointer},
    {.where = 0x40c820, .name = "read the pointer now", .invent = read_pointer},
    {.where = 0x40c734, .name = "update the pointer", .invent = show_pointer},
    {.where = 0x40c290, .name = "limit the pointer", .eax = Half, .edx = Half, .ebx = Half, .ecx = Half},
    {.where = 0x42f5b0, .name = "load a picture file", .eax = Text, .invent = load_picture},
    {.where = 0x40b698, .name = "make a list of keys", .eax = Full, .answer = Answer::Address}, {.where = 0x40b6e4, .name = "drop the list of keys", .eax = Full},
    {.where = 0x40b70c, .name = "has somebody typed", .eax = Full, .invent = has_typed}, {.where = 0x40b71c, .name = "typed key", .eax = Full, .invent = type},
    {.where = 0x426bbc, .name = "try a volume", .eax = Full}, {.where = 0x426c3c, .name = "load the click", .eax = Text, .edx = Full}, {.where = 0x426dbc, .name = "drop the click", .eax = Full},
    {.where = 0x42ece4, .name = "repeat the picture"}, {.where = 0x42eddc, .name = "lock to draw"},
    {.where = 0x40940c, .name = "run a dialog", .eax = Full, .invent = choose}, {.where = 0x4090a0, .name = "draw a dialog", .eax = Full, .edx = Full, .ebx = Full},
    {.where = 0x429558, .name = "list the saved games", .eax = Full, .edx = Full, .invent = list_games},
    {.where = 0x408884, .name = "choose a saved game", .eax = Full, .invent = choose_game}, {.where = 0x408a30, .name = "options"}, {.where = 0x409e40, .name = "credits"},
    {.where = 0x403800, .name = "play a level", .eax = Text}, {.where = 0x40384c, .name = "play a saved game", .eax = Full}, {.where = 0x417c88, .name = "volume of the music", .eax = Full},
    {.where = 0x418750, .name = "open", .eax = Text, .edx = Text, .answer = Answer::Address}, {.where = 0x418b8c, .name = "close a file", .eax = Full},
    {.where = 0x40bb34, .name = "open the mouse"}, {.where = 0x40bc5c, .name = "close the mouse"},
    {.where = 0x418c00, .name = "go to", .eax = Full, .edx = Full, .ebx = Full}, {.where = 0x418c58, .name = "place in a file", .eax = Full, .answer = Answer::Address},
    {.where = 0x418d08, .name = "write a file", .edx = Full, .ebx = Full, .ecx = Full, .invent = write_file},
    {.where = 0x418c78, .name = "read a file", .edx = Full, .ebx = Full, .ecx = Full, .invent = read_file}, {.where = 0x418d24, .name = "get a character", .eax = Full, .invent = get_character},
    {.where = 0x418e48, .name = "at the end", .eax = Full, .invent = [](const Regs&, uint32_t chance) { return uint32_t(chance % 40 == 0); }},
    {.where = 0x427fd0, .name = "start the levels", .eax = Full, .edx = Full, .ebx = Full, .ecx = Full, .stack = 1, .wide = 1}, {.where = 0x428ff4, .name = "enter a level", .eax = Text},
    {.where = 0x429ad8, .name = "enter a saved level", .eax = Full}, {.where = 0x4294b4, .name = "leave the level"}, {.where = 0x42a3f0, .name = "end the levels"},
    {.where = 0x42b11c, .name = "step of the level", .invent = next_step}, {.where = 0x43227c, .name = "read the joystick"},
    {.where = 0x403294, .name = "start all parts of the program"}, {.where = 0x403240, .name = "end all parts of the program"}, {.where = 0x408b28, .name = "main menu of the program"},
    {.where = 0x40b2d8, .name = "record the keys", .eax = Full}, {.where = 0x40b43c, .name = "end the record of keys"}, {.where = 0x40b4c0, .name = "replay the keys", .eax = Full}, {.where = 0x40b668, .name = "end the replay of keys"},
    {.where = 0x40c2ac, .name = "record the movements", .eax = Full}, {.where = 0x40c444, .name = "end the record of movements"}, {.where = 0x40c4c8, .name = "replay the movements", .eax = Full}, {.where = 0x40c63c, .name = "end the replay of movements"},
    {.where = 0x417b74, .name = "end the music"}, {.where = 0x4035d0, .name = "free all fonts"}, {.where = 0x40bd20, .name = "end the use of the mouse"}, {.where = 0x40ad50, .name = "end the keyboard"}, {.where = 0x432230, .name = "end the joystick"},
    {.where = 0x430328, .name = "end the pieces"}, {.where = 0x4278e4, .name = "end the films"}, {.where = 0x427738, .name = "end the clock"}, {.where = 0x426b9c, .name = "end the sound"},
    {.where = 0x42e668, .name = "close the display"}, {.where = 0x42c384, .name = "end the devices"}, {.where = 0x4180ac, .name = "end the disc"}, {.where = 0x42cec0, .name = "end the only instance"},
    {.where = 0x403110, .name = "", .invent = [](const Regs&, uint32_t) { return 0u; }}, {.where = 0x42c008, .name = "find the size of a level", .invent = [](const Regs&, uint32_t chance) { ref<uint32_t>(0x512408) = chance % 3 ? chance : 0x1400000; return 0u; }},
    {.where = 0x418f88, .name = "open the store", .eax = Text, .edx = Byte, .answer = Answer::Address}, {.where = 0x41909c, .name = "close the store", .eax = Full},
    {.where = 0x4190a4, .name = "write to the store", .eax = Full, .edx = Full, .ebx = Full, .ecx = Full, .invent = mostly},
    {.where = 0x419198, .name = "read from the store", .eax = Full, .edx = Full, .ebx = Full, .ecx = Full, .invent = mostly},
};
rehearsal::Subject with_effects(rehearsal::Subject s) { s.effects = effects(); return s; }
bool try_once(const Trial& t, const Regs& from) {
    static std::set<addr> tried;
    if (!t.vary || rehearsal::silent() || rehearsal::active() || !tried.insert(t.subject.where).second) return true;
    const Data real;
    std::mt19937 random(1998);
    bool good = true;
    for (int n = 0; n < t.variations; ++n) {
        Regs r = from;
        t.vary(random, r);
        good &= rehearsal::agree(with_effects(t.subject), r, true);
        real.restore();
    }
    return good;
}
} // namespace
const rehearsal::Table* effects() { static const rehearsal::Table* const table = rehearsal::make_table({rehearsal::script_effects(), kEffects}); return table; }
bool prove(const Trial& t, Call& c, addr original) { return prove_with({}, t, c, original); }
bool prove_with(std::span<const Trial> related, const Trial& t, Call& c, addr original) {
    watch::begin();
    bool good = try_once(t, c.r);
    for (const Trial& other : related) good &= try_once(other, c.r);
    return rehearsal::prove(with_effects(t.subject), c, original) && good;
}
bool not_compared(Call& c, addr original) {
    c.r.eax = call_with(original, c.r, {c.args[0], c.args[1], c.args[2], c.args[3]});
    return true;
}
} // namespace ijh::port::screen

namespace ijh::port {
std::span<const Function> screens() {
    static const std::vector<Function> all = [] {
        using namespace screen;
        std::vector<Function> v;
        effects();
        for (const auto list : {canvas_functions(), drawing_functions(), pointer_functions(), dialog_functions(), loading_functions(), start_functions(), file_functions()}) v.insert(v.end(), list.begin(), list.end());
        if (rehearsal::comparing()) for (const Function& f : v) if (f.prove && f.prove != not_compared) rehearsal::check_on_the_way(f);
        return v;
    }();
    return all;
}
} // namespace ijh::port
