// The description of a level (LEVEL.Y, or LEVEL.TXT if it is not compiled), section by section.
#include <cstring>
#include <format>
#include "core/log.h"
#include "port/levels.h"
#include "port/levels_platform.h"
#include "port/levels_trial.h"
#include "port/levels_words.h"

namespace ijh::port::level {
using namespace guest;
using namespace resource;
namespace {
constexpr uint32_t kCompiledMark = 0xfefefefe, kTileNameLength = 0x40;
constexpr addr kTileName = 0x5124c5;
int16_t read_short(LevelText& t) { return int16_t(read_number(t)); }
uint8_t read_light(LevelText& t) { return uint8_t(int(double(read_decimal(t)) * 255)); }

File* open_compiled(const char* name, uint32_t version) {
    std::string path = with_extension(name, "Y");
    File* const f = open_file(path.data(), "rb");
    if (!f) return nullptr;
    const char* const complaint = read<uint32_t>(*f) != kCompiledMark ? "Invalid" : read<uint32_t>(*f) != version ? "Obsolete" : nullptr;
    if (complaint) { log::info(log::Cat::Simulation, "{} Y file detected: {}", complaint, path); close_file(f); return nullptr; }
    return f;
}

struct LevelReader {
    LevelText& text;
    const bool state_follows;

    void next() const { keyword() = int8_t(next_keyword(text)); }
    void wrong(const std::string& message) const { complain(text, "WLD: " + message); }

    void tiles() const {
        read_number(text);
        const auto count = uint16_t(read_number(text));
        for (uint32_t n = 0; n < count; ++n) {
            outside::show_loading();
            read_tile_name();
            if (!add_picture_file(ptr<char>(kTileName), tile(n + 1))) give_up(std::string("Unable to load tile ") + ptr<char>(kTileName) + ".");
        }
        next();
        if (keyword() != EndTiles) wrong("TILES section missing ENDTILES.");
    }
    void read_tile_name() const {
        char* const name = ptr<char>(kTileName);
        if (text.compiled) { resource::read(*text.in, name, 1, kTileNameLength); return; }
        const char* const word = words::next(reinterpret_cast<words::Reader&>(text.words));
        if (!word || !std::strcmp(word, "ENDTILES")) wrong("Premature end of Tile list.");
        std::strcpy(name, word);
        if (text.compiles) write(*text.out, name, kTileNameLength, 1);
    }

    void map() const {
        const auto n = uint16_t(read_number(text));
        if (n > kMaps) wrong(std::format("Invalid map number {}.  Max is {}.", n, kMaps));     // number 32 would lie behind the last one
        Map& m = map_at(n);
        if (m.used) wrong(std::format("Map {} already defined.", n));
        m.used = 1;
        const auto measure = [&](uint16_t& to, const char* what) {
            to = uint16_t(read_number(text));
            if (!to) wrong(std::string(what) + " must not be zero.");
        };
        unsigned known = 0;
        for (;;) {
            outside::show_loading();
            next();
            if (keyword() == MapSection) break;                  // the first row
            switch (keyword()) {
            case TileWidth: measure(m.tile_w, "TILEW"); known |= 1; break;
            case TileHeight: measure(m.tile_h, "TILEH"); known |= 2; break;
            case Width: measure(m.columns, "WIDTH"); known |= 4; break;
            case Height: measure(m.rows, "HEIGHT"); known |= 8; break;
            default: wrong("Invalid keyword in MAP section.");
            }
        }
        if (known != 0xf) wrong("Map width and height must be defined before map data.");
        m.cells = allocate(uint32_t(m.columns) * m.rows * 4);
        rows(m);
        next();
        if (keyword() != EndMap) wrong("MAP section missing ENDMAP.");
        outline(m);
    }
    void rows(Map& m) const {
        for (uint32_t y = 0;;) {
            outside::show_loading();
            for (uint32_t x = 0; x < m.columns; ++x) ref<uint32_t>(m.cells + (y * m.columns + x) * 4) = uint16_t(read_number(text));
            if (++y >= m.rows) return;
            next();
            if (keyword() != MapSection) wrong("Invalid keyword in MAP section.");
        }
    }
    void skip_map() const {
        do {
            next();
            if (keyword() == End) wrong("MAP section missing ENDMAP.");
        } while (keyword() != EndMap);
    }

    void object() const {
        int32_t n = 0;
        if (!read_number_if_any(text, n)) {
            while (n < kObjects && port::object(n).used) ++n;
            if (n == kObjects) wrong("No more object slots available.");
        }
        read_object(text, port::object(n));
    }
    void point_light() const {
        Lamp& l = lamp(uint16_t(read_number(text)));
        l.x = uint16_t(read_number(text)); l.y = uint16_t(read_number(text)); l.z = uint16_t(read_number(text));
        for (uint8_t& part : l.color) part = read_light(text);
        l.range = uint16_t(read_number(text));
        l.used = 1;
    }
    void moved_areas() const {
        char name[0x80];
        std::strcpy(name, ptr<char>(read_text(text)));
        const int16_t x = read_short(text), y = read_short(text);
        load_areas(name, x, y);
    }
    void script() const {
        char* const name = ptr<char>(read_text(text));
        if (!load_global_module(name)) wrong(std::format("Unable to load script module \"{}\"", name));
    }

    void section() const {
        const bool all = !state_follows;
        switch (keyword()) {
        case Id: number() = uint16_t(read_number(text)); return;
        case Gravity: if (all) ref<double>(0x4ee1f8) = double(read_decimal(text)); return;
        case StepUp: if (all) ref<int16_t>(0x4ee200) = read_short(text); return;
        case Tiles: tiles(); return;
        case AreaMask: if (all) load_areas(ptr<char>(read_text(text)), 0, 0); return;
        case AreaMaskOffset: if (all) moved_areas(); return;
        case MapSection: if (all) map(); else skip_map(); return;
        case Handle: read_type(text, object_type(uint32_t(read_number(text)))); use_level_keywords(); return;
        case ObjectSection: if (all) object(); else skip_object(text); use_level_keywords(); return;
        case Script: script(); return;
        case CdTrack: if (all) outside::play_track(track() = read_number(text)); return;
        case Red: if (all) ambient().red = read_light(text); return;
        case Green: if (all) ambient().green = read_light(text); return;
        case Blue: if (all) ambient().blue = read_light(text); return;
        case PointLight: if (all) point_light(); return;
        case EndTiles: case EndMap: case EndObject: wrong("Invalid keyword found in Level file."); return;
        default: return;                                         // what the program does not use; next_keyword() leaves out the values
        }
    }
    void use_level_keywords() const { use_keywords(text, kLevelKeywords, kLevelKeywordCount); }
    void read() const {
        if (keyword() == kNoKeyword) {
            next();
            if (keyword() == Id) { number() = uint16_t(read_number(text)); next(); }
            else number() = kNoNumber;
        }
        for (; keyword() != End; next()) {
            outside::show_loading();
            section();
        }
        free_unwanted_types();
    }
};
} // namespace

void open_text(LevelText& t, char* name, TextUse use) {
    File* const compiled = use.compiled ? open_compiled(name, use.version) : nullptr;
    t.compiled = compiled != nullptr;
    if (use.compiled) t.in.value = to_guest(compiled);
    if (!compiled) {
        words::open(reinterpret_cast<words::Reader&>(t.words), name);
        t.compiles = use.compiles;
        if (t.compiles) {
            std::string path = with_extension(name, "Y");
            File* const out = open_file(path.data(), "wb");
            if (!out) give_up("Opening output file failed: " + path);
            t.out.value = to_guest(out);
            write(*out, &kCompiledMark, 4, 1);
            write(*out, &use.version, 4, 1);
            log::info(log::Cat::Simulation, "Writing binary file {}.", path);
        }
    }
    use_keywords(t, 0, 0);
    t.is_open = 1;
}
void close_text(LevelText& t) {
    if (t.compiled) close_file(t.in.get());
    else {
        words::close(reinterpret_cast<words::Reader&>(t.words));
        if (t.compiles) close_file(t.out.get());
    }
    t.is_open = 0;
}
void read_level(LevelText& t, bool state_follows) { LevelReader{t, state_follows}.read(); }

namespace {
void whole_level(const Call& c, Outputs& out) {
    level_text(ref<LevelText>(c.r.eax), out);
    trial::add_types(out);
    trial::add_what_scripts_change(out);
}
// Goes with them: 0x405344 0x405708 0x414a00 0x414a64 0x414aa4 0x414b4c 0x414b8c 0x414d88 0x4150e4 0x41510c 0x41513c 0x41516c 0x4151b0 0x415284 0x41531c 0x4153d8 0x4154c0
constexpr Function kFunctions[] = {
    {.where = 0x404d20, .name = "open a level's text", .run = [](Call& c) { open_text(ref<LevelText>(c.r.edx), ptr<char>(c.r.eax), {c.r.ebx != 0, c.r.ecx != 0, c.args[0]}); }, .prologue = 6,
     .stack_arguments = 1, .callee_pops = true, .result = 0, .outputs = [](const Call& c, Outputs& out) { out.push_back({c.r.edx, sizeof(LevelText)}); out.push_back(whole(c.r.eax)); trial::add_what_scripts_change(out); },
     .vary = trial::read_invented_texts, .variations = 1},
    {.where = 0x404f20, .name = "close a level's text", .run = [](Call& c) { close_text(ref<LevelText>(c.r.eax)); }, .prologue = 7, .result = 0,
     .outputs = [](const Call& c, Outputs& out) { level_text(ref<LevelText>(c.r.eax), out); }},
    {.where = 0x42875c, .name = "read a level", .run = [](Call& c) { read_level(ref<LevelText>(c.r.eax), int8_t(c.r.edx)); }, .prologue = 5, .result = 0, .outputs = whole_level},
};
} // namespace
std::span<const Function> reader_functions() { return kFunctions; }
} // namespace ijh::port::level
