#include "port/levels_trial.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <utility>
#include "port/levels.h"
#include "port/levels_platform.h"
#include "port/resources_journal.h"
#include "win32/host.h"

namespace ijh::port::level::trial {
using namespace guest;
using namespace resource;
namespace {
uint32_t run(addr f, uint32_t eax = 0, uint32_t edx = 0, uint32_t ebx = 0, uint32_t ecx = 0) {
    Regs r{};
    r.eax = eax; r.edx = edx; r.ebx = ebx; r.ecx = ecx;
    return call_with(f, r);
}
int in(std::mt19937& random, int from, int to) { return from + int(random() % uint32_t(to - from + 1)); }
bool one_in(std::mt19937& random, int n) { return random() % uint32_t(n) == 0; }
template <class T, size_t N> const T& any(std::mt19937& random, const T (&list)[N]) { return list[random() % N]; }
const char* any(std::mt19937& random, std::initializer_list<const char*> list) { return list.begin()[random() % list.size()]; }

// Texts for the program, each used for a while. Functions turn some of them into capitals.
addr text(const std::string& s) {
    constexpr uint32_t kRoom = 0x200, kTexts = 64;
    static const addr room = alloc(kRoom * kTexts);
    static uint32_t next = 0;
    const addr at = room + next++ % kTexts * kRoom;
    std::memset(ptr(at), 0, kRoom);
    std::memcpy(ptr(at), s.data(), std::min<size_t>(s.size(), kRoom - 1));
    return at;
}
std::filesystem::path host_file(const char* name) { return win32::host_path(name, true); }
void put_file(const char* name, const void* data, size_t bytes) { std::ofstream(host_file(name), std::ios::binary).write(static_cast<const char*>(data), std::streamsize(bytes)); }
template <class C> void put_file(const char* name, const C& contents) { put_file(name, contents.data(), contents.size() * sizeof contents[0]); }
void drop_file(const char* name) { std::error_code ec; std::filesystem::remove(host_file(name), ec); }
template <class T> void append(std::vector<uint8_t>& to, const T& v) { const auto* p = reinterpret_cast<const uint8_t*>(&v); to.insert(to.end(), p, p + sizeof v); }
void scramble(std::mt19937& random, void* at, size_t bytes) { for (size_t n = 0; n < bytes; ++n) static_cast<uint8_t*>(at)[n] = uint8_t(random()); }

constexpr const char* kPicture = "MISC\\LOAD2.TGA";

// ---- a level's description -------------------------------------------------------------------------------------------------
// Writes the same words as text and in the compiled form.
class Pen {
public:
    explicit Pen(std::mt19937& random) : random_(random) { append(compiled, 0xfefefefeu); append(compiled, 2u); }
    std::string written;
    std::vector<uint8_t> compiled;

    void keyword(int number, const char* name) {
        noise();
        written += '\n'; blanks(0);
        for (const char* c = name; *c; ++c) written += one_in(random_, 3) ? char(std::tolower(*c)) : *c;
        tag(0xfed1); append(compiled, int32_t(number));
    }
    void number(int32_t v) { value(v); tag(0xfed5); append(compiled, v); }
    void number_if(bool any, int32_t v) {
        if (any) value(v);
        tag(0xfed4); append(compiled, uint32_t(any));
        if (any) append(compiled, v);
    }
    void decimal(double v) { blanks(1); written += std::format("{:.5f}", v); tag(0xfed7); append(compiled, float(v)); }
    void truth(bool v) { blanks(1); written += v ? "True" : "FALSE"; tag(0xfed9); append(compiled, uint32_t(v)); }
    void name(const std::string& s) {
        blanks(1);
        written += '"' + s + '"';
        tag(0xfed3); append(compiled, uint32_t(s.size() + 1));
        compiled.insert(compiled.end(), s.c_str(), s.c_str() + s.size() + 1);
    }
    void tile(const std::string& s) {
        noise();
        written += '\n' + s;
        char room[0x40]{};
        s.copy(room, sizeof room - 1);
        compiled.insert(compiled.end(), room, room + sizeof room);
    }
    void noise() {                                   // what a reader passes over
        if (!one_in(random_, 4)) return;
        switch (in(random_, 0, 8)) {
        case 0: written += "\n\n"; break;
        case 1: written += "  ; IF 5 \"remark"; break;
        case 2: written += "\n / MAP 12"; break;
        case 3: written += std::format("\n#define {} {}", define_name(in(random_, 0, 30)), int32_t(random())); break;
        case 4: written += "\n#Message for the developers"; break;
        case 5: written += "\n#MEMRESET"; break;
        case 6: written += "\n#MEMCHECK used"; break;
        case 7: written += "\n#MEMAVAIL"; break;
        default: written += "\r"; break;
        }
    }
    void define(const std::string& name, int32_t v) { written += std::format("\n#DEFINE {} {}", name, v); }
    void include(const char* file) { written += std::format("\n#INCLUDE \"{}\"", file); }
private:
    static std::string define_name(int n) { return std::format("Name_{}", n); }
    void blanks(int least) { for (int n = in(random_, least, least + 2); n; --n) written += one_in(random_, 2) ? ' ' : '\t'; }
    void value(int32_t v) {
        blanks(1);
        if (one_in(random_, 6)) {                    // through a definition
            const std::string name = std::format("V{}{}", v < 0 ? "M" : "", v < 0 ? -int64_t(v) : int64_t(v));
            const size_t line = written.rfind('\n');
            written.insert(line == written.npos ? 0 : line, std::format("\n#define {} {}", name, v));
            written += name;
        } else written += std::to_string(v);
    }
    void tag(uint16_t t) { append(compiled, t); }
    std::mt19937& random_;
};

std::vector<uint8_t> make_areas(std::mt19937& random) {
    std::vector<uint8_t> f;
    const int areas = in(random, 0, 6), ways = in(random, 0, 5);
    append(f, 7u); append(f, 0u); append(f, uint32_t(areas)); append(f, uint32_t(ways));
    f.resize(0x20);
    const auto shorts = [&](size_t at, int count, int from, int to) { for (int n = 0; n < count; ++n) { const int16_t v = int16_t(in(random, from, to)); std::memcpy(&f[at + size_t(n) * 2], &v, 2); } };
    for (int n = 0; n < areas; ++n) {
        const size_t r = f.size();
        f.resize(r + 0x1b0);
        scramble(random, &f[r], 0x1b0);
        shorts(r, 6, -100, 3000);
        const int corners = in(random, 0, 30), rows = in(random, 0, 9), runs = in(random, 0, 40);
        f[r + 0x0c] = uint8_t(corners);
        shorts(r + 0x0d, corners * 2, -200, 3000);
        if (one_in(random, 3)) shorts(r + 0x0d, corners * 2, 0, 3);              // corners at the same place, upright sides
        const uint32_t trigger = random() & 1, light = one_in(random, 4);
        std::memcpy(&f[r + 0x87], &trigger, 4); std::memcpy(&f[r + 0x8b], &light, 4);
        const bool mask = random() & 1;
        f[r + 0x9f] = mask ? uint8_t(in(random, 1, 2)) : uint8_t(0);
        shorts(r + 0xa8, 1, runs, runs); shorts(r + 0xaa, 1, rows, rows);
        for (int k = 0; k < corners; ++k) { const double slope = in(random, -1000, 1000) / 7.0; std::memcpy(&f[r + 0xb4 + size_t(k) * 8], &slope, 8); }
        if (mask && !light) for (int k = 0; k < rows * 2 + runs; ++k) f.push_back(uint8_t(random()));
    }
    for (int n = 0; n < ways * 24; ++n) f.push_back(uint8_t(random()));
    return f;
}

// A script as text with every kind of instruction.
class ScriptPen {
public:
    explicit ScriptPen(std::mt19937& random, bool all_texts) : random_(random) {
        text = one_in(random, 2) ? "" : "; a remark\n#DEFINE FIRST 20000\n#define SECOND";
        for (int n = 0, end = all_texts ? 256 : in(random, 0, 5); n < end; ++n) text += std::format("\nSTRING {} \"Text %d ; {}\"", all_texts ? n : in(random, 0, 255), random() % 1000);
        for (int n = in(random, 0, 4); n; --n) procedure(in(random, 0, 63));
        text += one_in(random, 2) ? "\n" : "\nSOMETHING ELSE 5\n";
    }
    std::string text;
private:
    struct Form { Ptr<const char> name; uint16_t least, most; };
    void parameters(int count) { for (; count; --count) text += one_in(random_, 9) ? " FIRST2" : std::format(" {}", in(random_, -5, 21100)); }
    void procedure(int number) {
        text += std::format("\n#define FIRST2 20007\nproc {}", number);
        int labels = in(random_, 1, 4), depth = 0;
        std::string kinds;
        for (int n = in(random_, 0, 40); n; --n) switch (in(random_, 0, 9)) {
        case 0: text += "\n If"; parameters(3); ++depth; kinds += 'i'; break;
        case 1: text += "\n While"; parameters(3); ++depth; kinds += 'w'; break;
        case 2: if (depth && kinds.back() == 'i') { text += "\n ELSE"; kinds.back() = 'e'; } break;
        case 3: if (depth) { text += "\n End"; --depth; kinds.pop_back(); } break;
        case 4: text += std::format("\n goto Label{}", in(random_, 0, labels)); break;
        case 5: text += std::format("\nLabel{}:", in(random_, 0, labels)); break;
        case 6: if (one_in(random_, 4)) text += "\n NoSuchOperation 5"; break;
        default: {
            const int operation = in(random_, 3, 195);
            const Form& f = ref<Form>(0x4468d0 + uint32_t(operation) * 8);
            if (!f.name) break;
            text += std::string("\n ") + f.name.get();
            parameters(f.least == f.most ? f.least : in(random_, f.least, f.most));
        }
        }
        while (depth--) text += "\n END";
        text += "\nENDPROC";
    }
    std::mt19937& random_;
};

constexpr const char* kScript = "IJDATA\\TRIAL.TXT", *kCompiledScript = "IJDATA\\TRIAL.X", *kAreaFile = "IJDATA\\TRIAL.ARM", *kLevel = "IJDATA\\TRIALLEV.TXT", *kCompiledLevel = "IJDATA\\TRIALLEV.Y",
    *kIncluded = "IJDATA\\TRIAL.INC", *kState = "IJDATA\\TRIAL.SAV";
// Of the variations of single functions, which may begin in the middle of an invented level.
constexpr const char* kOtherScript = "IJDATA\\OTHER.TXT", *kOtherCompiledScript = "IJDATA\\OTHER.X", *kOtherAreaFile = "IJDATA\\OTHER.ARM";
uint32_t& reads_compiled_scripts() { return ref<uint32_t>(0x45a250); }
uint32_t& writes_compiled_scripts() { return ref<uint32_t>(0x45a038); }

constexpr struct { int number; const char* name; } kLevelWords[] = {
    {0, "ID"}, {1, "LOADSCREEN"}, {2, "SIZE"}, {3, "GRAVITY"}, {4, "STEPUP"}, {5, "TILES"}, {6, "ENDTILES"}, {7, "AREAMASK"}, {8, "AREAMASKOFS"}, {9, "MAP"}, {10, "TILEW"}, {11, "TILEH"},
    {12, "WIDTH"}, {13, "HEIGHT"}, {14, "ENDMAP"}, {15, "BACKDROP"}, {16, "HOR"}, {17, "VER"}, {18, "ENDBACKDROP"}, {19, "HANDLE"}, {20, "OBJECT"}, {21, "ENDOBJECT"}, {22, "SCRIPT"}, {23, "CDTRACK"},
    {24, "RED"}, {25, "GREEN"}, {26, "BLUE"}, {27, "POINTLIGHT"}};
void word(Pen& p, int number) { p.keyword(number, kLevelWords[number].name); }
void a_map(std::mt19937& random, Pen& p, int number) {
    const int columns = in(random, 1, 7), rows = in(random, 1, 4);
    word(p, 9); p.number(number);
    int order[] = {10, 11, 12, 13};
    std::ranges::shuffle(order, random);
    for (int k : order) { word(p, k); p.number(k == 12 ? columns : k == 13 ? rows : in(random, 1, 300)); }
    for (int y = 0; y < rows; ++y) { word(p, 9); for (int x = 0; x < columns; ++x) p.number(one_in(random, 3) ? 0 : in(random, 1, 5)); }
    word(p, 14);
}
void an_object(std::mt19937& random, Pen& p, int type) {
    word(p, 20); p.number_if(one_in(random, 3), in(random, 0, 255));
    p.keyword(16, "HANDLE"); p.number(type);
    const auto light = [&] { return in(random, 0, 1000) / 1000.0; };
    for (int n = in(random, 0, 9); n; --n) switch (in(random, 0, 11)) {
    case 0: p.keyword(18, "X"); p.number(in(random, -10, 3000)); break;
    case 1: p.keyword(19, "Y"); p.number(in(random, -10, 3000)); break;
    case 2: p.keyword(20, "Z"); p.number(in(random, -10, 300)); break;
    case 3: p.keyword(21, "DIR"); p.number(in(random, 0, 7)); break;
    case 4: p.keyword(9, "ACTION"); p.number(in(random, 0, 63)); break;
    case 5: p.keyword(22, "FRAME"); p.decimal(in(random, 0, 90) / 8.0); break;
    case 6: p.keyword(23, "DESTACTION"); p.number(in(random, -1, 63)); break;
    case 7: p.keyword(24, "PBMAGNET"); p.number(in(random, 0, 70000)); break;
    case 8: p.keyword(25, "RED"); p.decimal(light()); break;
    case 9: p.keyword(26, "GREEN"); p.decimal(light()); break;
    case 10: p.keyword(27, "BLUE"); p.decimal(light()); break;
    default: p.keyword(15, "INIT"); p.number(in(random, 19990, 21100)); p.number(in(random, -300, 300)); break;
    }
    p.keyword(17, "ENDOBJECT");
}
void a_level(std::mt19937& random, Pen& p, bool fresh) {
    if (one_in(random, 2)) { word(p, 0); p.number(in(random, 100, 900)); }
    int type = in(random, 0, 20), map = 0;
    bool has_script = false, has_type = false;
    for (int n = in(random, 0, 14); n; --n) switch (in(random, 0, 14)) {
    case 0: word(p, 0); p.number(in(random, 100, 900)); break;
    case 1: word(p, 3); p.decimal(in(random, 1, 100) / 9.0); break;
    case 2: word(p, 4); p.number(in(random, 0, 99)); break;
    case 3: {
        const int count = in(random, 0, 3);
        word(p, 5); p.number(random() % 9); p.number(count);
        for (int k = 0; k < count; ++k) p.tile(kPicture);
        word(p, 6);
        break;
    }
    case 4: word(p, 7); p.name(kAreaFile); break;
    case 5: word(p, 8); p.name(kAreaFile); p.number(in(random, -500, 500)); p.number(in(random, -500, 500)); break;
    case 6: if (!fresh || map < 32) a_map(random, p, map++); break;
    case 7:
        word(p, 19); p.number(++type); has_type = true;
        if (one_in(random, 2)) { p.keyword(1, "PERSISTENT"); p.truth(random() & 1); }
        if (one_in(random, 2)) { p.keyword(2, "SCRIPT"); p.name(kScript); }
        if (one_in(random, 2)) { p.keyword(15, "INIT"); p.number(in(random, 20000, 20099)); p.number(in(random, -300, 300)); }
        p.keyword(0, "ENDHANDLE");
        break;
    case 8: case 9: if (has_type) an_object(random, p, type); break;
    case 10: if (!has_script) { word(p, 22); p.name(kScript); has_script = true; } break;
    case 11: word(p, 23); p.number(in(random, -1, 9)); break;
    case 12: word(p, in(random, 24, 26)); p.decimal(in(random, 0, 1000) / 1000.0); break;
    case 13:
        word(p, 27); p.number(in(random, 0, 31));
        for (int k = 0; k < 3; ++k) p.number(in(random, 0, 3000));
        for (int k = 0; k < 3; ++k) p.decimal(in(random, 0, 1000) / 1000.0);
        p.number(in(random, 0, 500));
        break;
    default: word(p, 15); p.number(1); word(p, 16); p.number(2); p.number(3); word(p, 17); word(p, 18); break;
    }
}

LevelText& a_text() { static const addr place = alloc(sizeof(LevelText)); return ref<LevelText>(place); }
void open_level(bool compiled, bool compiles) {
    Regs r{};
    r.eax = text(kLevel); r.edx = to_guest(&a_text()); r.ebx = compiled; r.ecx = compiles;
    call_with(0x404d20, r, {2});
}
void read_words(std::mt19937& random) {              // the single functions
    Pen p(random), inner(random);
    p.define("FIVE", 5); p.define("No", 0);
    enum Kind { Number, NumberIfAny, Truth, Text, Nothing };
    std::vector<std::vector<Kind>> lines;
    const auto fill = [&](Pen& pen, int count) {
        for (; count; --count) {
            std::vector<Kind> kinds;
            pen.keyword(in(random, 0, 27), any(random, kLevelWords).name);
            for (int n = in(random, 0, 4); n; --n) switch (kinds.emplace_back(Kind(in(random, 0, 4)))) {
            case Number: pen.number(int32_t(random())); break;
            case NumberIfAny: pen.number_if(true, in(random, -9, 9)); break;
            case Truth: if (one_in(random, 2)) pen.truth(random() & 1); else pen.written += one_in(random, 2) ? " five" : " NO"; break;
            case Text: pen.name(std::string(size_t(one_in(random, 5) ? in(random, 100, 200) : in(random, 0, 20)), 'x') + " y"); break;
            default: pen.written += one_in(random, 4) ? ' ' + std::string(150, 'w') : " left;over"; break;
            }
            lines.push_back(std::move(kinds));
        }
    };
    fill(p, in(random, 1, 10));
    if (one_in(random, 2)) {
        p.include(kIncluded);
        inner.define("FIVE", 5); inner.define("No", 0);
        fill(inner, in(random, 0, 4));
        fill(p, in(random, 0, 5));
    }
    p.written += one_in(random, 2) ? "" : "\n\n";
    put_file(kIncluded, inner.written);
    put_file(kLevel, p.written);
    open_level(false, one_in(random, 2));
    const addr t = to_guest(&a_text()), number = alloc(4);
    run(0x404f5c, t, kLevelKeywordCount, kLevelKeywords);
    for (const auto& line : lines) {
        run(0x404f88, t);
        bool rest = true;                            // some values are left out, by the next keyword
        for (size_t n = 0; n < line.size() && rest; ++n) {
            rest = !one_in(random, 8);
            if (!rest) break;
            switch (line[n]) {
            case Number: run(0x4051a0, t); break;
            case NumberIfAny: run(0x405254, t, number); break;
            case Truth: run(0x405400, t); break;
            case Text: run(0x4054b4, t); break;
            default: rest = false; break;
            }
        }
        if (rest && one_in(random, 2)) run(0x405254, t, number);                 // there is none
    }
    run(0x404f88, t); run(0x404f88, t);
    guest::free(number);
    run(0x404f20, t);
}
void read_whole_level(std::mt19937& random) {
    put_file(kAreaFile, make_areas(random));
    put_file(kScript, ScriptPen(random, false).text);
    drop_file(kCompiledScript);
    const bool state_follows = one_in(random, 4), compiled = one_in(random, 2);
    Pen p(random);
    a_level(random, p, !state_follows);
    put_file(kLevel, p.written + "\n");
    append(p.compiled, uint16_t(0xfed1)); append(p.compiled, int32_t(-1));
    if (compiled) put_file(kCompiledLevel, p.compiled); else drop_file(kCompiledLevel);
    open_level(true, one_in(random, 2));
    const addr t = to_guest(&a_text());
    run(0x404f5c, t, kLevelKeywordCount, kLevelKeywords);
    if (one_in(random, 2)) keyword() = kNoKeyword; else keyword() = int8_t(run(0x404f88, t));
    run(0x42875c, t, state_follows);
    run(0x404f20, t);
    run(0x40dba4);
    if (one_in(random, 8)) {
        run(0x4294b4);
        name() = allocate(8);                        // which it has given back
    }
    run(0x40c888); run(0x419324); run(0x415520);
    for (uint32_t n = 0; n < kMaps; ++n) map_at(n).used = 0;
    for (uint32_t n = 0; n < kTiles; ++n) if (tile(n) != kNoNumber) { run(0x404378, tile(n)); tile(n) = kNoNumber; }
    for (uint32_t n = 0; n < kTypes; ++n) object_type(n) = {};
}

// ---- the state of a level --------------------------------------------------------------------------------------------------------
void disturb(std::mt19937& random) {
    static const addr rows = alloc(0x100), cells = alloc(0x400);
    const auto some = [&](int of) { return one_in(random, of); };
    for (int n = 0; n < kObjects; ++n) if (some(6)) {
        Object& o = object(n);
        scramble(random, &o, sizeof o);
        o.used = some(3) ? 0 : 1;
        o.target.value = some(2) ? 0 : to_guest(&object(in(random, 0, kObjects - 1)));
        o.path_length = uint16_t(in(random, 0, 16));
    }
    const auto spoil = [&](Area& a, bool solid) {
        scramble(random, &a, sizeof a);
        a.used = some(3) ? 0 : 1;
        a.corner_count = uint8_t(in(random, 0, 30));
        if (!solid) return;
        Mask& m = mask_of(a);
        m.there = some(2);
        m.row_count = uint16_t(in(random, 0, 9)); m.run_count = uint16_t(in(random, 0, 30));
        m.rows.value = rows; m.runs.value = rows + 0x40;
    };
    for (int n = 0; n < kAreas; ++n) if (some(8)) spoil(area(n), true);
    for (int n = 0; n < kLightAreas; ++n) if (some(8)) spoil(light_area(n), false);
    for (int n = 0; n < kLamps; ++n) if (some(3)) { scramble(random, &lamp(n), sizeof(Lamp)); lamp(n).used = random() & 1; }
    scramble(random, ptr(rows), 0x100); scramble(random, ptr(cells), 0x400);
    counts().way_points = in(random, 0, 140);
    if (some(2)) {
        Map& m = map_at(uint32_t(in(random, 1, 31)));
        m.used = 1;
        m.tile_w = uint16_t(random()); m.tile_h = uint16_t(random());
        m.columns = uint16_t(in(random, 0, 16)); m.rows = uint16_t(in(random, 0, 16));
        m.barrier_count = uint16_t(in(random, 0, 32));
        m.cells = cells;
    }
    followed_number() = uint16_t(in(random, 0, 3));
    for (uint32_t n = 0; n < 3; ++n) followed(n).value = some(3) ? 0 : to_guest(&object(in(random, 0, kObjects - 1)));
    scramble(random, &script::game_variable(0), kGameVariables * 2);
    if (some(4)) {
        const uint16_t n = free_picture_slot();
        free_picture_slot() = picture_slot(n).next_free;
        picture_slot(n).name.value = text(kPicture);
    }
    if (some(2) && counts().sounds) for (int k = in(random, 1, 5); k; --k) {
        const uint16_t n = free_sound_slot();
        free_sound_slot() = sound_slot(n);
        sound_slot(n) = animation_sound(random() % counts().sounds);
    }
    if (some(4)) for (int k = in(random, 1, 3); k && free_buffer_slot() != kNoNumber; --k) {
        const uint16_t n = free_buffer_slot();
        free_buffer_slot() = buffer_slot(n).next_free;
        buffer_slot(n).width = uint32_t(in(random, 1, 16)); buffer_slot(n).height = uint32_t(in(random, 1, 16));
    }
    number() = uint16_t(in(random, 100, 900));
}
std::vector<uint8_t> present_state() {
    File& f = *open_file(ptr<char>(text(kState)), "wb");
    write_state(f);
    std::vector<uint8_t> bytes;
    for (const files::Open& o : files::state()) if (o.used && o.name == f.name) bytes = o.written;
    close_file(&f);
    return bytes;
}

// ---- a step of the game with everything around it noted instead of done -----------------------------------------------------------------
enum What : uint8_t { Plain, FirstNumber, AllThree, Clock, Step, Load, Enter, Buffer, Sound };
struct Stub { addr where; const char* name; uint8_t prologue, stack; What what; };
constexpr Stub kStubs[] = {
    {0x42d158, "make a buffer", 5, 0, Buffer}, {0x42ef30, "draw to a buffer", 8, 0, FirstNumber}, {0x417c88, "keep the track playing", 5, 0, FirstNumber}, {0x42d17c, "lock the screen", 6, 0, FirstNumber},
    {0x42a910, "follow the view", 6, 0, Plain}, {0x42b590, "draw the map", 7, 0, Plain}, {0x410130, "draw the objects", 5, 0, Plain}, {0x42eddc, "lock again", 5, 0, Plain}, {0x4315e4, "paint", 5, 0, Plain},
    {0x42ee94, "unlock the screen", 5, 0, Plain}, {0x431744, "empty the picture", 5, 0, Plain}, {0x410e20, "draw the display", 7, 0, Plain}, {0x42e77c, "show the picture", 5, 0, Plain},
    {0x42ef1c, "draw to the screen", 5, 0, Plain}, {0x42ea6c, "drop a buffer", 5, 0, FirstNumber}, {0x410e58, "step", 5, 0, Step}, {0x427bc4, "film", 6, 0, FirstNumber}, {0x427474, "pause the sounds", 5, 0, Plain},
    {0x417bc0, "stop the track", 7, 0, Plain}, {0x4298c0, "save", 10, 0, AllThree}, {0x4294b4, "leave", 5, 0, Plain}, {0x429ad8, "load", 5, 0, Load}, {0x428ff4, "enter", 5, 0, Enter},
    {0x4281c4, "write the state", 5, 0, Plain}, {0x427760, "clock", 5, 0, Clock}, {0x42ede4, "lock a buffer", 7, 0, Plain}, {0x42ee9c, "unlock a buffer", 6, 0, Plain}, {0x4301b8, "make a small picture", 6, 5, Plain},
    {0x4271c8, "repeat a sound", 5, 0, Sound}, {0x4273f8, "set a volume", 5, 0, Sound},
};
struct Stage { bool quiet = false, only_devices = false, ours = false; uint32_t seed = 0, calls = 0; };
thread_local Stage t_stage;
std::array<addr, std::size(kStubs)> g_behind;

uint32_t chance() {                                  // the same for both versions
    if (t_stage.ours != rehearsing()) { t_stage.ours = rehearsing(); t_stage.calls = 0; }
    uint32_t x = t_stage.seed + ++t_stage.calls * 0x9e3779b9u;
    x = (x ^ x >> 16) * 0x85ebca6bu; x = (x ^ x >> 13) * 0xc2b2ae35u;
    return x ^ x >> 16;
}
void wish(uint32_t c) {                              // what scripts and dialogs may leave behind
    const auto maybe = [&](int bit, int of) { return (c >> bit) % uint32_t(of) == 0; };
    ref<uint32_t>(0x51236c) |= maybe(0, 7);
    ref<uint32_t>(0x512374) |= maybe(3, 7);
    ref<uint32_t>(0x512464) |= maybe(6, 9);
    ref<uint32_t>(0x512420) |= maybe(9, 7);
    if (maybe(12, 4) && !ref<addr>(0x5123f0)) { ref<addr>(0x5123f0) = allocate(16); std::strcpy(ptr<char>(ref<addr>(0x5123f0)), "LEVELS\\NEXT.TXT"); }
}
template <size_t I> void on_stub(Call& c) {
    const Stub& s = kStubs[I];
    const bool device = s.what == Buffer || s.what == Sound;
    if (!t_stage.quiet || (t_stage.only_devices && !device)) {
        c.r.eax = s.stack ? call_with(g_behind[I], c.r, {c.args[0], c.args[1], c.args[2], c.args[3], c.args[4]}) : call_with(g_behind[I], c.r);
        return;
    }
    const uint32_t v = chance();
    std::string note = s.name;
    if (s.what == FirstNumber || s.what == AllThree || s.what == Load) note += std::format(" {:#x}", c.r.eax);
    if (s.what == AllThree || s.what == Buffer) note += std::format(" {:#x} {:#x} {:#x}", c.r.eax, c.r.edx, c.r.ebx);
    if (s.what == Sound) note += std::format(" {:#x} {}", c.r.eax, uint16_t(c.r.edx));
    if (s.what == Enter) note += std::string(" ") + ptr<char>(c.r.eax);
    if (s.stack) {
        note += std::format(" {:#x} {:#x} {:#x} {:#x} {:#x} {:#x}", c.r.eax, uint16_t(c.r.edx), c.args[0], c.args[1], c.args[2], c.args[3]);
        ref<Surface>(c.args[4]) = {1, 80, 80, 0, 0, 1, {}, 80, allocate(80), 0};
    }
    journal::note(std::move(note));
    c.r.eax = v;
    if (s.what == Buffer) c.r.eax = 1;
    if (s.what == Clock) c.r.eax = t_stage.seed + t_stage.calls + (v & 1);
    if (s.what == Step) wish(v);
    if (s.what == Load || s.what == Enter) number() = uint16_t(v % 5 ? v % 1000 : kNoNumber);
}
template <size_t... I> void install_stubs(std::index_sequence<I...>) { ((g_behind[I] = hook(kStubs[I].where, kStubs[I].name, &on_stub<I>, kStubs[I].stack * 4u, kStubs[I].prologue)), ...); }
void begin_stage(std::mt19937& random, bool only_devices = false) {   // the latter: only what drawing buffers and playing sounds would do is noted
    [[maybe_unused]] static const bool installed = (install_stubs(std::make_index_sequence<std::size(kStubs)>()), true);
    t_stage = {true, only_devices, false, uint32_t(random()), 0};
    journal::undo_later([] { t_stage = {}; });
}
void on_dialog(Call& c) {
    const uint32_t v = chance();
    if (c.r.edx) ref<uint32_t>(c.r.edx) = v % 100;
    journal::note(std::format("dialog {:#x}", c.r.edx));
    c.r.eax = v % 3 != 0;
}
} // namespace

void add_what_scripts_change(Outputs& out) {
    static const addr seed = call_with(0x434f65, Regs{});
    out.push_back({seed, 4});
    out.push_back(sounds());
    out.push_back(cached_pictures());
}
void add_types(Outputs& out) { for (uint32_t n = 0; n < kTypes; ++n) everything_of(object_type(n), out); }
void vary_area_file(std::mt19937& random, Regs& r) {
    put_file(kOtherAreaFile, make_areas(random));
    r.eax = text(kOtherAreaFile);
    r.edx = uint32_t(in(random, -900, 900)); r.ebx = uint32_t(in(random, -900, 900));
    counts() = {in(random, 0, 40), in(random, 0, 190), in(random, 0, 140), 0, 0};
}
void vary_map(std::mt19937& random, Regs& r) {
    static const addr cells = alloc(0x1000);
    Map& m = map_at(uint32_t(in(random, 0, 31)));
    m.tile_w = uint16_t(in(random, 1, 400)); m.tile_h = uint16_t(in(random, 1, 400));
    m.columns = uint16_t(in(random, 0, 4)); m.rows = uint16_t(in(random, 0, 4));
    m.cells = cells;
    const int filled = in(random, 1, 9);
    for (uint32_t n = 0; n < uint32_t(m.columns) * m.rows; ++n) ref<uint32_t>(cells + n * 4) = in(random, 0, 9) < filled ? uint32_t(in(random, 1, 90)) : 0;
    r.eax = to_guest(&m);
}
void vary_module(std::mt19937& random, Regs& r) {
    static const std::string given = ptr<char>(r.eax);        // a real one, compiled
    const bool writes = one_in(random, 5);
    put_file(kOtherScript, ScriptPen(random, writes).text);
    drop_file(kOtherCompiledScript);
    reads_compiled_scripts() = random() & 1;
    writes_compiled_scripts() = writes;
    const int used = one_in(random, 20) ? 64 : in(random, 0, 10);
    for (int n = 0; n < used; ++n) { script::Module& m = script::module(uint32_t(n)); m.used = 1; std::strcpy(m.name, std::format("MODULE{}.TXT", n).c_str()); }
    if (used && one_in(random, 4)) std::strcpy(script::module(uint32_t(used - 1)).name, kOtherScript);
    if (used < 64) script::module(uint32_t(used)).used = 0;
    r.eax = text(!writes && one_in(random, 4) ? given : kOtherScript);      // to write, the original needs all 256 texts
    static const addr number = alloc(4);
    r.edx = number;
}
void vary_state_to_write(std::mt19937& random, Regs& r) {
    disturb(random);
    r.eax = run(0x418750, text(kState), text("wb"));
}
void vary_state_to_read(std::mt19937& random, Regs& r) {
    begin_stage(random, true);
    if (!one_in(random, 5)) disturb(random);
    put_file(kState, present_state());
    clear_scripts(); clear_world();
    for (uint32_t n = 0; n < kMaps; ++n) map_at(n).used = 0;
    if (one_in(random, 3)) number() = 0;
    r.eax = run(0x418750, text(kState), text("rb"));
}
void vary_game_to_save(std::mt19937& random, Regs& r) {
    static const addr picture = alloc(sizeof(Surface)), pixels = alloc(kPreviewBytes);
    scramble(random, ptr(pixels), kPreviewBytes);
    ref<Surface>(picture).pixels = pixels;
    const std::string big(size_t(in(random, 0, 200000)), 'L');
    for (const char* name : {"IJDATA\\00998.LVL", "IJDATA\\00999.LVL"}) if (one_in(random, 2)) put_file(name, big); else drop_file(name);
    r.eax = uint32_t(in(random, 0, 1) ? 90 : in(random, 0, 7));
    r.edx = text(std::string(size_t(in(random, 0, 80)), 'n')); r.ebx = picture;
    journal::undo_later([] { drop_file("IJDATA\\00998.LVL"); drop_file("IJDATA\\00999.LVL"); });
}
void vary_game_to_load(std::mt19937& random, Regs& r) {
    static int next = 0;
    begin_stage(random, true);
    put_file("IJDATA\\00998.LVL", std::string(size_t(in(random, 0, 200)), 'L'));
    r.eax = uint32_t(next++ % 6);
    for (uint32_t n = 0; n < kMaps; ++n) map_at(n).used = 0;
    for (uint32_t n = 0; n < kTiles; ++n) tile(n) = kNoNumber;
    journal::undo_later([] { drop_file("IJDATA\\00998.LVL"); });
}
void vary_list(std::mt19937& random, Regs& r) {
    static const addr list = alloc(9 * sizeof(GameInList));
    scramble(random, ptr(list), 9 * sizeof(GameInList));
    r.eax = list; r.edx = uint32_t(in(random, 0, 9));
}
void vary_step(std::mt19937& random, Regs&) {
    constexpr uint32_t kPitch = 1280, kRows = 400;
    static const addr screen = alloc(kPitch * kRows);
    begin_stage(random);
    ref<addr>(0x44704c) = screen; ref<uint32_t>(0x447048) = kPitch;      // nobody locks the real one
    scramble(random, ptr(screen + kPitch * (kRows - 1)), kPitch);
    pictures_shown() = in(random, 0, 3);
    for (const addr key : {0x468dd0u + 0x39, 0x468dd0u + 0x1c}) ref<uint8_t>(key) = one_in(random, 2) ? uint8_t(0x80) : uint8_t(0);
    for (const addr before : {0x5123acu, 0x5123b4u}) ref<uint32_t>(before) = random() & 1;
    ref<addr>(0x5123f0) = 0;
    ref<addr>(0x512414) = random();
    for (const addr wanted : {0x51236cu, 0x512374u, 0x512464u, 0x512420u}) ref<uint32_t>(wanted) = 0;
    ref<Surface>(0x512380) = {};
    if (one_in(random, 2)) { ref<Surface>(0x512380).flags = 1; ref<Surface>(0x512380).pixels = allocate(32); }
    ref<uint32_t>(0x512378) = random() % 9; ref<uint32_t>(0x51237c) = random() % 9;
    if (one_in(random, 3)) number() = kNoNumber;
}
void vary_dialog(std::mt19937& random, Regs& r) {
    static const addr dialog = make_thunk("dialog of a trial", &on_dialog, 0), buffer = alloc(sizeof(script::Buffer));
    begin_stage(random);
    for (const addr place : {0x51240cu, 0x5123b0u, 0x512370u}) ref<addr>(place) = dialog;
    script::Buffer& b = ref<script::Buffer>(buffer);
    b.pixels = random(); b.width = random(); b.height = random();
    r.eax = buffer; r.edx = 0;
}
void vary_end(std::mt19937& random, Regs&) {
    if (one_in(random, 5)) ref<uint32_t>(0x446f0c) = 0;      // not prepared; the opposite cannot be invented, because the sounds may be gone already
    for (uint32_t n = 0; n < kTypes; ++n) if (object_type(n).used) { object_type(n).persistent = random() & 1; object_type(n).wanted = random() & 1; }
    put_file("IJDATA\\00998.LVL", std::string("left"));
    journal::undo_later([] { drop_file("IJDATA\\00998.LVL"); });
}
void use_folders(std::mt19937& random, Regs& r) {
    namespace fs = std::filesystem;
    const auto is_folder = [](const char* path) { run(0x4072ec, text(path)); };
    for (const char* path : {".", "SAVE", "IJDATA", "NOTHING", "C:\\IronJohn\\SAVE", "SAVE\\00001", "PROG.FNT", "SAVE\\0000*", "*.*", "SAVE\\00001\\"}) is_folder(path);
    for (const char* path : {"IJDATA", "TRIAL1\\A\\B", "TRIAL1\\A\\C\\", "TRIAL1\\A\\C", "C:\\IronJohn\\TRIAL2\\D", "TRIAL2\\X.LVL", "PROG.FNT\\E", "\\F"}) run(0x40733c, text(path));
    for (int k = 0; k < 12; ++k) {
        int n = 0;
        for (const int bytes : {0, 100, 0xffff, 0x1fffe, in(random, 0, 300000)}) if (one_in(random, 2)) { put_file(std::format("TRIAL1\\A\\F{:03}.LVL", n).c_str(), std::string(size_t(bytes), char('a' + n))); ++n; }
        put_file("TRIAL1\\A\\B\\OTHER.TXT", std::string("other"));
        for (const char* from : {"TRIAL1\\A\\*.LVL", "C:\\IronJohn\\TRIAL1\\A\\*.LVL", "SAVE\\00001\\*.LVL", "NOTHING\\*.*"}) run(0x4074a0, text(from), text(one_in(random, 5) ? "NOTHING" : "TRIAL2\\D"));
        run(0x407848, text("TRIAL1\\A\\F%03.3d.LVL"), text(""));
        if (one_in(random, 2)) { run(0x40733c, text("TRIAL1\\A\\SUB.LVL")); put_file("TRIAL1\\A\\SUB.LVL\\INNER.LVL", std::string("inner")); }
        run(0x407688, text(any(random, {"TRIAL1\\A\\*.LVL", "TRIAL1\\A\\*.TXT", "TRIAL1\\*.*", "NOTHING\\*.*"})));
        run(0x4073d4, text(any(random, {"TRIAL1\\A\\B", "TRIAL2", "NOTHING", "C:\\IronJohn\\TRIAL1\\A"})));
        run(0x4073d4, text("TRIAL1\\A\\SUB.LVL"));
        for (const char* path : {"TRIAL1\\A\\B", "TRIAL2\\D"}) run(0x40733c, text(path));
    }
    std::error_code ec;
    for (const char* name : {"TRIAL1", "TRIAL2"}) fs::remove_all(host_file(name), ec);
    r.eax = text("SAVE");
}
void read_invented_texts(std::mt19937& random, Regs&) {
    for (int k = 0; k < 100; ++k) read_words(random);
    for (int k = 0; k < 100; ++k) read_whole_level(random);
    for (const char* name : {kScript, kCompiledScript, kAreaFile, kLevel, kCompiledLevel, kIncluded, kState, kOtherScript, kOtherCompiledScript, kOtherAreaFile}) drop_file(name);
}
} // namespace ijh::port::level::trial
