// The clock, the start of the game's own data, and what is left of the program's sharing of devices, window and memory between its threads: plain values,
// because our version has one thread.
#include "core/log.h"
#include "port/media.h"
#include "port/media_calls.h"
#include "port/media_trial.h"
#include "port/script_engine.h"
#include <atomic>
#include <charconv>
#include <cstring>

namespace ijh::port::medium {
using namespace guest;

// ---- the clock ---------------------------------------------------------------------------------------------------------------
// It runs on a thread of its own, and everything that has a speed waits for it.
constexpr int kTicksPerSecond = 72;
namespace {
uint32_t& clock() { return ref<uint32_t>(0x50e8d4); }
uint32_t& stopwatch() { return ref<uint32_t>(0x50e8d0); }     // when the loading of a level began
uint32_t& clock_runs() { return ref<uint32_t>(0x446f04); }
void tick() { std::atomic_ref(clock()).fetch_add(1); }
} // namespace
void start_clock() {
    clock() = 0;
    stopwatch() = clock();
    platform::start_clock(kTicksPerSecond, tick);
    clock_runs() = 1;
}
void end_clock() {
    if (!clock_runs()) return;
    clock_runs() = 0;
    platform::stop_clock();
}

namespace {
// ---- the game ----------------------------------------------------------------------------------------------------------------
// Numbers of the files that scripts have open; they form a list, the first one in use last.
void start_script_files() {
    constexpr int kFiles = 16;
    struct Entry { addr next, kind, file; };
    addr last = 0;
    for (int n = 0; n < kFiles; ++n) {
        const addr e = 0x45b4f0 + addr(n) * addr(sizeof(Entry));
        ref<Entry>(e).next = last;
        last = e;
    }
    ref<addr>(0x45b5b0) = last;                               // free
    ref<addr>(0x45b5b4) = 0;                                  // in use
}
// Levels that have been left are kept in a folder until the game ends.
void empty_folder_for_levels() {
    constexpr addr kFolder = 0x45a14c, kFolderExists = 0x4072ec, kMakeFolder = 0x40733c, kDeleteFiles = 0x407688;
    if (!call(kFolderExists, {.eax = kFolder})) {
        if (!call(kMakeFolder, {.eax = kFolder})) give_up("Unable to create the folder for levels");
        return;
    }
    const engine::Scratch files(0x110);
    std::strcpy(ptr<char>(files.at()), ptr<const char>(kFolder));
    if (!std::string_view(ptr<const char>(files.at())).ends_with('\\')) std::strcat(ptr<char>(files.at()), "\\");
    std::strcat(ptr<char>(files.at()), "*.LVL");
    call(kDeleteFiles, {.eax = files.at()});
}
struct Dialogs { addr save, load, options; };                 // functions that ask the player
void start_game(const Dialogs& dialogs, const addr* fonts, uint32_t font_count) {
    ref<addr>(0x51240c) = dialogs.save;
    ref<addr>(0x5123b0) = dialogs.load;
    ref<addr>(0x512370) = dialogs.options;
    ref<uint32_t>(0x512374) = 0;                              // save wanted
    ref<uint32_t>(0x51236c) = 0;                              // load wanted
    std::memcpy(ptr(0x50eae0), fonts, font_count * sizeof(addr));
    ref<uint32_t>(0x512418) = font_count;

    constexpr uint32_t kPictures = 64, kPictureBytes = 6'000'000, kSounds = 256;
    constexpr addr kStartPictures = 0x403fe0;
    call(kStartPictures, {.eax = kPictures, .edx = kPictureBytes});
    start_sound_list(kSounds);
    start_stores();
    start_script_files();
    empty_folder_for_levels();

    constexpr int kTiles = 256;
    constexpr uint16_t kNoTile = 0xffff;
    for (int n = 0; n < kTiles; ++n) ref<uint16_t>(0x50eb20 + addr(n) * 2) = kNoTile;
    ref<int32_t>(0x5123ec) = view().width / 2;                // what the view follows is kept in its middle, and a third above its lower edge
    ref<int32_t>(0x5123f4) = view().height * 2 / 3;
    camera_x() = camera_y() = 0;
    ref<uint16_t>(0x51246e) = 1;                              // number of followed objects
    for (int n = 0; n < 3; ++n) ref<addr>(0x512458 + addr(n) * 4) = 0;
    ref<uint32_t>(0x512464) = 0;                              // end wanted
    for (int n = 0; n < 3; ++n) ref<uint8_t>(0x5124c1 + addr(n)) = 0xff;    // light where no lamp shines
    ref<uint32_t>(0x446f0c) = 1;                              // started
}
void start_memory() {
    constexpr int32_t kSupposed = 14'000'000;                 // bytes that are said to be there; only messages use it
    ref<int32_t>(0x46934c) = kSupposed;
    ref<uint32_t>(0x4467f4) = 1;
}
void write_setting(addr section, addr key, int value, addr file) {
    char text[16]{};
    std::to_chars(text, std::end(text), value);
    platform::write_setting(section, key, text, file);
}

// ---- sharing -----------------------------------------------------------------------------------------------------------------
// A value of the program that is in use for a time. The original lets others wait until it is given back.
struct Shared { uint32_t& value; int32_t& users; };
Shared window() { return {ref<uint32_t>(0x512a04), ref<int32_t>(0x512a00)}; }
Shared instance() { return {ref<uint32_t>(0x5129e8), ref<int32_t>(0x5129ec)}; }
template <Shared (*What)()> void set(Call& c) { What().value = c.r.eax; }
template <Shared (*What)()> void use(Call& c) { ++What().users; c.r.eax = What().value; }
template <Shared (*What)()> void leave(Call&) { --What().users; }
void start_sharing(Call&) {
    window().value = 0; window().users = 0;
    instance().value = 0; instance().users = 0;
    ref<uint32_t>(0x447030) = 1;
}
void end_sharing(Call&) { ref<uint32_t>(0x447030) = 0; }

// While another program is in front, the devices belong to that one, and each device has a function that lets go of it and takes it again. In our
// host this program is always in front: 0x42c414, which calls them, is never called.
struct FocusHandler { addr function, parameter; };
FocusHandler& focus_handler() { return ref<FocusHandler>(0x5129c8); }
uint32_t& may_use_devices() { return ref<uint32_t>(0x5129d4); }
int32_t& device_users() { return ref<int32_t>(0x5129d8); }
uint32_t& devices_started() { return ref<uint32_t>(0x447020); }
void start_devices(Call&) {
    constexpr addr kNothing = 0x42c310;                       // an empty function
    may_use_devices() = 1;
    focus_handler() = {kNothing, 0};
    device_users() = 0;
    devices_started() = 1;
}
void end_devices(Call&) {
    if (!devices_started()) return;
    devices_started() = 0;
    focus_handler().function = 0;
}
void set_focus_handler(Call& c) {
    if (c.r.ebx) ref<FocusHandler>(c.r.ebx) = focus_handler();
    focus_handler() = {c.r.eax, c.r.edx};
}
void use_devices(Call& c) { ++device_users(); c.r.eax = 1; }  // the original can fail only on another thread
void leave_devices(Call&) { --device_users(); }

// DirectInput, for as long as the original's mouse needs it.
uint32_t& direct_input() { return ref<uint32_t>(0x447028); }
int32_t& direct_input_users() { return ref<int32_t>(0x447024); }
uint32_t& direct_input_started() { return ref<uint32_t>(0x44702c); }
void use_direct_input(Call&) {
    [[maybe_unused]] constexpr addr kCreate = 0x43f634;       // in the import table
    [[maybe_unused]] constexpr uint32_t kVersion = 0x500;
    const bool first = ++direct_input_users() == 1;
    if constexpr (kReference) if (first && imported(kCreate, {instance().value, kVersion, to_guest(&direct_input()), 0})) give_up("INPUT: no DirectInput");
    direct_input_started() = 1;
}
// A mistake of the original: only the first of its users to leave is counted, because the mark is one for all.
void leave_direct_input(Call&) {
    if (!direct_input_started()) return;
    direct_input_started() = 0;
    if (--direct_input_users() == 0) direct_input() = 0;      // not released: it happens only when the program ends
}

uint32_t& single_run() { return ref<uint32_t>(0x447034); }
void claim_single_run(Call& c) { single_run() = platform::claim_single_run(ptr<const char>(c.r.eax)); c.r.eax = single_run() != 0; }
void end_single_run(Call&) {
    if (single_run()) platform::end_single_run(single_run());
    single_run() = 0;
}

// Joysticks never reach the game: src/input turns controllers into keys, and the emulated DirectInput names none. So these keep a mark and nothing else.
uint32_t& joysticks_started() { return ref<uint32_t>(0x448750); }

// ---- the list of functions, with invented situations --------------------------------------------------------------------------
using Random = std::mt19937;
void sharing(Random& r, Call& c) {
    for (const Shared& s : {window(), instance()}) { s.value = r() % 3 * 8; s.users = int32_t(r() % 3); }
    ref<uint32_t>(0x447030) = r() % 2;
    may_use_devices() = 1; device_users() = int32_t(r() % 3); devices_started() = r() % 2;
    focus_handler() = {addr(r()), addr(r())};
    direct_input_users() = int32_t(r() % 3); direct_input_started() = direct_input_users() && r() % 4;
    joysticks_started() = r() % 2;
    single_run() = r() % 3;
    c.r.eax = r() % 4; c.r.edx = r(); c.r.ebx = r() % 3 ? trial::memory(sizeof(FocusHandler)) : 0;
}
void old_handler(const Call& c, std::vector<Function::Output>& out) { if (c.r.ebx) out.push_back({c.r.ebx, sizeof(FocusHandler)}); }
addr text(const char* s) { const addr a = trial::memory(uint32_t(std::strlen(s)) + 1); std::strcpy(ptr<char>(a), s); return a; }
constexpr auto kProve = &trial::prove;
constexpr Function kFunctions[] = {
    // Goes with them: 0x40581c 0x418f84
    {.where = 0x4057e8, .name = "start the files of scripts", .run = [](Call&) { start_script_files(); }, .prologue = 6, .result = 0, .vary_call = sharing, .variations = 1, .prove = kProve},
    {.where = 0x40a190, .name = "write a setting", .run = [](Call& c) { write_setting(c.r.eax, c.r.edx, int(c.r.ebx), c.r.ecx); }, .prologue = 5, .result = 0,
     .vary_call = [](Random& r, Call& c) { c.r.eax = text("Options"); c.r.edx = text("Music"); c.r.ecx = text("IronJohn.INI"); c.r.ebx = r() % 3 ? r() % 100 - 20 : r(); }, .variations = 200, .prove = kProve},
    // Goes with them: 0x42cfbc 0x42cff4
    {.where = 0x40b770, .name = "start the memory", .run = [](Call&) { start_memory(); }, .prologue = 9, .result = 0, .prove = kProve},
    {.where = 0x427694, .name = "tick of the clock", .run = [](Call&) { tick(); }, .prologue = 5, .stack_arguments = 1, .callee_pops = true, .result = 0, .prove = &trial::pass, .shown_by = 0x4276cc},
    {.where = 0x4276cc, .name = "start the clock", .run = [](Call&) { start_clock(); }, .prologue = 5, .result = 0, .prove = &trial::prove_clock_start},
    {.where = 0x427738, .name = "end the clock", .run = [](Call&) { end_clock(); }, .prologue = 7, .result = 0, .vary_call = [](Random& r, Call&) { clock_runs() = r() % 2; }, .variations = 10, .prove = kProve},
    {.where = 0x427760, .name = "read the clock", .run = [](Call& c) { c.r.eax = clock(); }, .prologue = 5, .prove = &trial::pass, .shown_by = 0x4276cc},
    {.where = 0x427fd0, .name = "start the game", .run = [](Call& c) { start_game({c.r.eax, c.r.edx, c.r.ebx}, ptr<const addr>(c.r.ecx), c.args[0]); c.r.eax = 1; }, .prologue = 8, .stack_arguments = 1, .callee_pops = true,
     .vary_call = [](Random& r, Call& c) {
         c.r.eax = r(); c.r.edx = r(); c.r.ebx = r(); c.args[0] = r() % 4; c.r.ecx = trial::memory(16);
         for (uint32_t n = 0; n < 4; ++n) ref<uint32_t>(c.r.ecx + n * 4) = r();
         ref<uint32_t>(0x446ef8) = r() % 2;
         ref<int32_t>(0x447050) = int(r() % 1500); ref<int32_t>(0x447054) = int(r() % 500);
         std::strcpy(ptr<char>(0x45a14c), r() % 2 ? "C:\\IronJohn\\SAVE" : "TEMP\\");
     }, .variations = 200, .prove = kProve},
    {.where = 0x42c314, .name = "start the devices", .run = start_devices, .prologue = 8, .result = 0, .vary_call = sharing, .variations = 20, .prove = kProve},
    {.where = 0x42c384, .name = "end the devices", .run = end_devices, .prologue = 8, .result = 0, .vary_call = sharing, .variations = 20, .prove = kProve},
    {.where = 0x42c3d0, .name = "set what follows the focus", .run = set_focus_handler, .prologue = 5, .result = 0, .outputs = old_handler, .vary_call = sharing, .variations = 50, .prove = kProve},
    {.where = 0x42c49c, .name = "may devices be used", .run = [](Call& c) { c.r.eax = may_use_devices(); }, .prologue = 5, .vary_call = sharing, .variations = 5, .prove = kProve},
    {.where = 0x42c4a4, .name = "use the devices", .run = use_devices, .prologue = 9, .vary_call = sharing, .variations = 50, .prove = kProve},
    {.where = 0x42c4e4, .name = "leave the devices", .run = leave_devices, .prologue = 7, .result = 0, .vary_call = sharing, .variations = 50, .prove = kProve},
    {.where = 0x42c770, .name = "use DirectInput", .run = use_direct_input, .prologue = 8, .result = 0, .vary_call = sharing, .variations = 50, .prove = kProve},
    {.where = 0x42c7d8, .name = "leave DirectInput", .run = leave_direct_input, .prologue = 9, .result = 0, .prove = kProve},
    {.where = 0x42c818, .name = "DirectInput", .run = [](Call& c) { c.r.eax = direct_input(); }, .prologue = 5, .vary_call = sharing, .variations = 5, .prove = kProve},
    {.where = 0x42c820, .name = "start the sharing", .run = start_sharing, .prologue = 5, .result = 0, .vary_call = sharing, .variations = 20, .prove = kProve},
    {.where = 0x42c9fc, .name = "end the sharing", .run = end_sharing, .prologue = 6, .result = 0, .vary_call = sharing, .variations = 20, .prove = kProve},
    {.where = 0x42cb2c, .name = "set the window", .run = set<window>, .prologue = 5, .result = 0, .vary_call = sharing, .variations = 50, .prove = kProve},
    {.where = 0x42cbe4, .name = "use the window", .run = use<window>, .prologue = 5, .vary_call = sharing, .variations = 50, .prove = kProve},
    {.where = 0x42cc60, .name = "leave the window", .run = leave<window>, .prologue = 5, .result = 0, .vary_call = sharing, .variations = 50, .prove = kProve},
    {.where = 0x42ccd0, .name = "set the instance", .run = set<instance>, .prologue = 5, .result = 0, .vary_call = sharing, .variations = 50, .prove = kProve},
    {.where = 0x42cd6c, .name = "use the instance", .run = use<instance>, .prologue = 5, .vary_call = sharing, .variations = 50, .prove = kProve},
    {.where = 0x42cde8, .name = "leave the instance", .run = leave<instance>, .prologue = 5, .result = 0, .vary_call = sharing, .variations = 50, .prove = kProve},
    {.where = 0x42ce60, .name = "is it the only run", .run = claim_single_run, .prologue = 5, .vary_call = [](Random& r, Call& c) { sharing(r, c); c.r.eax = text("Name"); }, .variations = 50, .prove = kProve},
    {.where = 0x42cec0, .name = "end the only run", .run = end_single_run, .prologue = 8, .result = 0, .vary_call = sharing, .variations = 20, .prove = kProve},
    // Goes with them: 0x431ff8
    {.where = 0x4321c8, .name = "start the joysticks", .run = [](Call&) { joysticks_started() = 1; }, .prologue = 8, .result = 0, .prove = kProve},
    {.where = 0x432230, .name = "end the joysticks", .run = [](Call&) { joysticks_started() = 0; }, .prologue = 7, .result = 0, .vary_call = sharing, .variations = 20, .prove = kProve},
    {.where = 0x43227c, .name = "read the joysticks", .run = [](Call&) {}, .prologue = 11, .result = 0, .prove = kProve},
};
} // namespace
Functions start_functions() { return listed<kFunctions>(); }
} // namespace ijh::port::medium
