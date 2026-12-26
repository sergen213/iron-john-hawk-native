// From the start of the program to its end: its options and settings, everything that is started and ended around the main menu and the levels.
#include "port/screens.h"
#include "port/screens_files.h"
#include "port/script_engine.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace ijh::port::screen {
using namespace guest;
namespace {
// ---- options of the command line ---------------------------------------------------------------------------------------------------------------------------
uint32_t& replays() { return ref<uint32_t>(0x4445c8); }            // -R FILE: the keyboard and the mouse from a recording
uint32_t& records() { return ref<uint32_t>(0x4445cc); }            // -W FILE
uint32_t& one_step() { return ref<uint32_t>(0x4445d4); }           // -X
addr& recording_name() { return ref<addr>(0x44f160); }
addr& first_level() { return ref<addr>(0x44f164); }
addr& recording() { return ref<addr>(0x44f168); }                  // file

void read_options(int count, const addr* words) { // [0x403ae8]; the first word is the program's name
    if (count == 1) { first_level() = 0; return; }
    for (int n = 1; n < count; ++n) {
        const char* const word = ptr<const char>(words[n]);
        if (*word != '/' && *word != '-') {
            if (first_level()) engine::give_up("Only one level can be named.");
            first_level() = words[n];
            continue;
        }
        switch (std::toupper(uint8_t(word[1]))) {
        case 'R': replays() = 1; recording_name() = words[++n]; break;
        case 'W': records() = 1; recording_name() = words[++n]; break;
        case 'X': one_step() = 1; break;
        default: break;
        }
    }
}
// The words of a command line. The first one may stand in quotation marks; the original does not know them elsewhere.
std::vector<std::string> words_of(const std::string& line) {
    constexpr size_t kMost = 15;
    constexpr const char* kSpace = " \t\v\r\f";
    std::vector<std::string> words;
    size_t at = 0;
    if (line.starts_with('"')) {
        const size_t end = std::min(line.find('"', 1), line.size());
        words.push_back(line.substr(1, end - 1));
        at = end + 1;
    }
    while (words.size() < kMost && at < line.size() && (at = line.find_first_not_of(kSpace, at)) != line.npos) {
        const size_t end = std::min(line.find_first_of(kSpace, at), line.size());
        words.push_back(line.substr(at, end - at));
        at = end;
    }
    return words;
}

// ---- settings (IronJohn.INI) -----------------------------------------------------------------------------------------------------------------------------------
void read_settings() { // [0x4047a0]
    const auto folder = [](const char* name, const std::string& otherwise, addr to) {
        const std::string v = platform::setting("Paths", name, otherwise);
        std::memcpy(ptr(to), v.c_str(), v.size() + 1);
        return v;
    };
    const auto inside = [](std::string path, const char* name) { return (path.ends_with('\\') ? path : path + '\\') + name; };
    const std::string work = folder("WRKPath", ".\\", 0x45a36c);
    const std::string levels = folder("TMPPath", inside(work, "IJDATA"), 0x45a14c);
    folder("SAVPath", inside(work, "SAVE"), 0x459c20);
    const std::string disc = folder("CDDPath", ".\\", 0x45a258);
    folder("LCDPath", disc, 0x459e30);
    folder("LHDPath", levels, 0x459f34);
    folder("SMKPath", inside(disc, "VIDEOS"), 0x45a044);

    struct Number { const char *section, *name; int otherwise; addr to; bool is_level = false; };              // level: 0 to 10
    constexpr Number kNumbers[] = {
        {"Build", "ReadXFiles", 1, 0x45a250}, {"Build", "WriteXFiles", 0, 0x45a038}, {"Build", "ReadBinaryText", 1, 0x45a364}, {"Build", "WriteBinaryText", 0, 0x45a148},
        {"Options", "Violence", 0, 0x45a368}, {"Options", "NoCDAudio", 0, 0x45a254},
        {"Options", "SoundVolume", 10, 0x45a03c, true}, {"Options", "MusicVolume", 9, 0x459e2c, true}, {"Options", "MouseSensitivity", 3, 0x45a360, true},
        {"Options", "MinDiskFree", 10 << 20, 0x45a35c}, {"Options", "MaxDiskUsed", 100 << 20, 0x45a040}};
    for (const Number& n : kNumbers) {
        const int v = platform::setting(n.section, n.name, n.otherwise);
        ref<int32_t>(n.to) = n.is_level ? std::clamp(v, 0, 10) : v;
    }
}

// ---- fonts ------------------------------------------------------------------------------------------------------------------------------------------------------
uint32_t& have_fonts() { return ref<uint32_t>(0x4445d0); }
void load_fonts() { // [0x403530]
    constexpr struct { FontNumber number; addr name; addr load; } kFiles[] = {{SmallFont, 0x449588, 0x42f938}, {TextFont, 0x4495b4, 0x42f790}, {DialogFont, 0x4495e4, 0x42f790}};
    for (const auto& f : kFiles) {
        font(f.number) = engine::call(f.load, {.eax = f.name});
        if (!font(f.number)) engine::give_up("A font cannot be loaded.");
    }
    have_fonts() = 1;
    ref<uint32_t>(0x44f058) = kFonts;
}
void free_fonts() { // [0x4035d0]
    if (!std::exchange(have_fonts(), 0)) return;
    for (const FontNumber n : {DialogFont, TextFont, SmallFont}) if (font(n)) { engine::call(0x42fbb8, {.eax = font(n)}); font(n) = 0; }
}

// ---- parts of the program -------------------------------------------------------------------------------------------------------------------------------------------
constexpr addr kAfterError = 0x40313c;
void start_program() { // [0x403294]
    engine::call(0x4068f4, {}, {kAfterError});                    // messages
    engine::call(0x40b770, {.eax = 14 << 20});                    // count of the memory in use
    engine::call(0x4047a0);                                       // settings
    engine::call(0x417fd0);                                       // disc
    engine::call(0x42c314);                                       // sharing of the devices
    engine::call(0x42d8b4);                                       // screen
    engine::call(0x42e55c, {.eax = 0, .edx = 0});
    engine::call(0x4269c0);                                       // sound
    engine::call(0x4276cc);                                       // clock
    engine::call(0x4278a8);                                       // films
    engine::call(0x430270, {.eax = uint32_t(canvas().w), .ecx = 1000, .edx = uint32_t(canvas().h), .ebx = 2000});
    engine::call(0x4057e8);                                       // files of scripts
    engine::call(0x4321c8);                                       // joystick
    engine::call(0x40ac7c);                                       // keyboard
    engine::call(0x40bcb8);                                       // pointer
    limit_pointer(0, 0, kPageWidth, canvas().h);
    engine::call(0x403530);                                       // fonts
    engine::call(0x417ad0);                                       // music
}
void end_program() { // [0x403240]
    constexpr addr kEnds[] = {0x42a3f0 /* levels */, 0x417b74 /* music */, 0x4035d0 /* fonts */, 0x40bd20 /* pointer */, 0x40ad50 /* keyboard */, 0x432230 /* joystick */, 0x40581c,
                              0x430328, 0x4278e4 /* films */, 0x427738 /* clock */, 0x426b9c /* sound */, 0x42e668 /* screen */, 0x42c384, 0x4180ac /* disc */, 0x42cec0};
    for (const addr end : kEnds) engine::call(end);
}
void end_recordings() { // [0x403738]
    if (std::exchange(replays(), 0)) {
        engine::call(0x40b668);
        engine::call(0x40c63c);
        file::close(recording());
        if (first_level()) engine::give_back(std::exchange(first_level(), 0));
    }
    if (std::exchange(records(), 0)) {
        engine::call(0x40b43c);
        engine::call(0x40c444);
        file::close(recording());
    }
}
bool is_ending = false;                   // because of an error, which may lead to others
void end_after_error(const char* why) { // [0x40313c]
    if (std::exchange(is_ending, true)) return;
    const std::string text = std::string("Iron John exited with error message:\n") + why + "\n";
    end_recordings();
    constexpr addr kEnds[] = {0x417b74, 0x4035d0, 0x40ad50, 0x4278e4, 0x427738, 0x426b9c, 0x42cec0, 0x42e668, 0x42c384};
    for (const addr end : kEnds) engine::call(end);
    platform::show_error(text);
}

// ---- running -----------------------------------------------------------------------------------------------------------------------------------------------------------
void run_level() { // [0x4037a8]
    constexpr addr kReplayEnded = 0x468d7d;
    bool done = one_step();
    do {
        engine::call(0x43227c);           // joystick
        engine::call(0x40bd8c);           // mouse
        engine::call(0x40add4);           // keyboard
        done |= engine::call(0x42b11c) != 0;
        done |= replays() && ref<uint8_t>(kReplayEnded);
    } while (!done);
}
void play(addr enter, uint32_t what) {
    constexpr addr kSaveDialog = 0x408660, kLoadDialog = 0x408884, kOptionsDialog = 0x408a30, kHero = 0x47d6e8;
    engine::call(0x427fd0, {.eax = kSaveDialog, .ecx = kFontList, .edx = kLoadDialog, .ebx = kOptionsDialog}, {ref<uint32_t>(0x44f058)});
    engine::call(enter, {.eax = what});
    engine::call(0x42a348, {.eax = kHero});                       // the view follows him
    run_level();
    engine::call(0x4294b4);
    engine::call(0x42a3f0);
}
void open_replay() {                      // a recording begins with the length and the name of the level
    const engine::Shared<std::array<char, 3>> mode({'r', 'b', 0});
    const addr in = recording() = file::open(recording_name(), mode.at());
    if (!in) engine::give_up("The recording cannot be opened.");
    uint16_t length = 0;
    file::read(in, length);
    if (length) {
        first_level() = engine::take_memory(length + 1u);
        file::read(in, first_level(), length);
        ref<char>(first_level() + length) = 0;
    } else first_level() = 0;
    engine::call(0x40b4c0, {.eax = in});  // keyboard
    engine::call(0x40c4c8, {.eax = in});  // mouse
}
void begin_recording() {
    const engine::Shared<std::array<char, 3>> mode({'w', 'b', 0});
    const addr out = recording() = file::open(recording_name(), mode.at());
    if (!out) engine::give_up("The recording cannot be made.");
    const uint16_t length = uint16_t(first_level() ? std::strlen(ptr<const char>(first_level())) : 0);
    file::write(out, length);
    if (first_level()) file::write(out, first_level(), length);
    engine::call(0x40b2d8, {.eax = out});
    engine::call(0x40c2ac, {.eax = out});
}
void run_program(int count, const addr* words) { // [0x403898]
    constexpr uint32_t kNoMusic = ~0u;
    read_options(count, words);
    engine::call(0x403294);
    engine::call(0x417ea0, {.eax = kNoMusic});
    if (replays()) open_replay();
    else if (records()) begin_recording();
    if (first_level() && ref<char>(first_level())) engine::call(0x403800, {.eax = first_level()});
    else {
        const engine::Shared<std::array<char, 10>> film(std::to_array("INTRO.SMK"));
        engine::call(0x427bc4, {.eax = film.at()});
        engine::call(0x417ea0, {.eax = kNoMusic});
        engine::call(0x408b28);
    }
    end_recordings();
    engine::call(0x403240);
}
void run_from_windows(uint32_t instance) { // [0x403bac]
    engine::call(0x42c820);               // sharing of the window
    engine::call(0x42ccd0, {.eax = instance});
    std::vector<addr> words;
    for (const std::string& w : words_of(platform::command_line())) words.push_back(guest::strdup(w));  // needed until the end
    words.push_back(0);
    run_program(int(words.size()) - 1, words.data());
}

// ---- for the comparison --------------------------------------------------------------------------------------------------------------------------------------------------
struct Words { addr list[16]; char text[16][12]; };
Words& words() { static const addr a = alloc(sizeof(Words)); return ref<Words>(a); }
void vary_flags(std::mt19937& r, Regs&) {
    replays() = r() % 3 == 0; records() = r() % 3 == 0; one_step() = r() % 4 == 0;
    recording() = 0x1000; recording_name() = to_guest(words().text[0]); first_level() = r() % 2 ? to_guest(words().text[1]) : 0;
}
void vary_options(std::mt19937& r, Regs& regs) {
    static constexpr const char* kWords[] = {"-r", "/R", "-w", "/W", "-x", "/X", "-z", "LEVEL", "B.TXT", ""};
    Words& w = words();
    const int count = 1 + int(r() % 5);
    for (int n = 0; n < 16; ++n) { std::strcpy(w.text[n], n < count ? kWords[r() % std::size(kWords)] : "after"); w.list[n] = to_guest(w.text[n]); }
    replays() = records() = one_step() = 0; first_level() = 0; recording_name() = w.list[15];
    regs.eax = uint32_t(count); regs.edx = to_guest(w.list);
}
void vary_level(std::mt19937& r, Regs& regs) { vary_flags(r, regs); std::strcpy(words().text[1], "LEVEL.TXT"); regs.eax = to_guest(words().text[1]); }
void on_loop(Call&) { run_level(); }
void on_play(Call& c) { play(0x428ff4, c.r.eax); }
void on_play_saved(Call& c) { play(0x429ad8, c.r.eax); }
void on_run(Call& c) { run_program(int(c.r.eax), ptr<const addr>(c.r.edx)); }
void on_end(Call&) { end_program(); }
void on_end_recordings(Call&) { end_recordings(); }

constexpr Trial kRelated[] = {{{0x403738, on_end_recordings, 0, 0}, vary_flags, 2000}};
bool prove_run(Call& c, addr original) { return prove_with(kRelated, {{0x403898, on_run, 0, 0}, vary_options, 2000}, c, original); }

// Goes with them: 0x403ae8 0x403bac 0x403e58 0x403898
// Never needed: 0x4034d4 looks for a second game that runs, 0x403e58 catches crashes and 0x40363c lets divisions by 0 be some, all of which is the machine's
// business; 0x403110 writes numbers into the log and 0x404c80 and 0x42fe9c would; 0x404c74 clears a mark that nobody reads; nothing calls 0x40366c.
constexpr Function kFunctions[] = {
    {.where = 0x403ef0, .name = "run the program", .run = [](Call& c) { run_from_windows(c.args[0]); c.r.eax = 0; }, .prologue = 5, .stack_arguments = 4, .callee_pops = true, .prove = not_compared, .shown_by = 0x403898},
    {.where = 0x403898, .name = "program with its options", .run = on_run, .prologue = 6, .result = 0, .prove = prove_run},
    {.where = 0x403294, .name = "start all parts", .run = [](Call&) { start_program(); }, .prologue = 11, .result = 0, .prove = not_compared, .shown_by = 0x403898},
    {.where = 0x403240, .name = "end all parts", .run = on_end, .prologue = 5, .result = 0, .prove = proof<0x403240, on_end>},
    {.where = 0x40313c, .name = "end after an error", .run = [](Call& c) { end_after_error(ptr<const char>(c.r.eax)); }, .prologue = 9, .result = 0, .prove = not_compared, .shown_by = 0x403240},
    {.where = 0x403738, .name = "end the recordings", .run = on_end_recordings, .prologue = 8, .result = 0, .prove = proof<0x403738, on_end_recordings, 0, vary_flags>},
    {.where = 0x4037a8, .name = "steps of a level until its end", .run = on_loop, .prologue = 8, .result = 0, .prove = proof<0x4037a8, on_loop, 0, vary_flags>},
    {.where = 0x403800, .name = "play a level", .run = on_play, .prologue = 6, .result = 0, .prove = proof<0x403800, on_play, 0, vary_level>},
    {.where = 0x40384c, .name = "play a saved game", .run = on_play_saved, .prologue = 6, .result = 0, .prove = proof<0x40384c, on_play_saved, 0, vary_level>},
    {.where = 0x4047a0, .name = "read the settings", .run = [](Call&) { read_settings(); }, .prologue = 5, .result = 0},
    {.where = 0x403530, .name = "load the fonts", .run = [](Call&) { load_fonts(); }, .prologue = 7, .result = 0},
    {.where = 0x4035d0, .name = "free the fonts", .run = [](Call&) { free_fonts(); }, .prologue = 11, .result = 0,
     .outputs = [](const Call&, resource::Outputs& out) { for (int n = 0; n < kFonts; ++n) out.push_back({font(FontNumber(n)), sizeof(Font)}); }},
};
} // namespace
std::span<const Function> start_functions() { return kFunctions; }
} // namespace ijh::port::screen
