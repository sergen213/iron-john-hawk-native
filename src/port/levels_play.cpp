// From one level to the next: entering and leaving a level, and the loop that runs it.
#include <cmath>
#include <cstring>
#include <format>
#include "core/log.h"
#include "port/levels.h"
#include "port/levels_moments.h"
#include "port/levels_platform.h"
#include "port/levels_trial.h"
#include "port/levels_words.h"
#include "port/script_engine.h"

namespace ijh::port::level {
using namespace guest;
using namespace resource;
namespace {
constexpr uint32_t kTicksPerStep = 5;                // 14.4 steps a second
constexpr uint32_t kLastRow = 399;                   // of the screen; it is made black
constexpr double kTicksPerSecond = 72;
constexpr addr kFirstPicture = 0x51277e;             // a buffer for the first picture of a level

// What the scripts want to be done at the end of the step, and what the dialogs have given.
uint32_t& load_wanted() { return ref<uint32_t>(0x51236c); }
uint32_t& save_wanted() { return ref<uint32_t>(0x512374); }
int32_t& save_slot() { return ref<int32_t>(0x512378); }
int32_t& load_slot() { return ref<int32_t>(0x51237c); }
Surface& save_picture() { return ref<Surface>(0x512380); }
constexpr addr kSaveName = 0x512470;
addr& next_level() { return ref<addr>(0x5123f0); }   // name of its description, on the heap
uint32_t& quit_wanted() { return ref<uint32_t>(0x512464); }
uint32_t& film_wanted() { return ref<uint32_t>(0x512420); }
addr film() { return ref<addr>(0x512414); }
uint32_t& levels_are_ready() { return ref<uint32_t>(0x446f0c); }          // since the program prepared the folder of the states

Surface& bar() { return ref<Surface>(0x51242c); }                         // of the loading picture
Surface& loading_frame(uint32_t n) { return ref<Surface>(0x50e920 + n * uint32_t(sizeof(Surface))); }
constexpr uint32_t kLoadingFrames = 10;

double seconds_loading() {                           // since a script has reset it
    return ref<double>(0x50e8c0) = (double(ref<uint32_t>(0x50e8d4)) - double(ref<uint32_t>(0x50e8d0))) * (1 / kTicksPerSecond);
}
void drop_loading_pictures() {
    if (load_size() != kUnknownSize) { release_pixels(bar()); return; }
    for (uint32_t n = 0; n < kLoadingFrames; ++n) release_pixels(loading_frame(n));
}
// The original's library rounds an exact half up when it prints, ours to the even digit: 0.25 is 0.3 there.
double rounded_up(double v, double steps) { return std::floor(v * steps + 0.5) / steps; }
// How much was read, for the bar the next time and for the developers.
void note_loading() {
    const double seconds = seconds_loading();
    load_size() = read_so_far(0);
    const double rate = double(load_size()) / seconds * (1.0 / (1 << 20));
    log::debug(log::Cat::Simulation, "loaded {} bytes in {:.1f} s", load_size(), seconds);
    std::string path = with_extension(ptr<char>(name()), "SIZ");
    if (File* const f = open_file(path.data(), "wb")) { write(*f, &load_size(), 1, 4); close_file(f); }
    if (const files::Stream f = files::open("LOAD.LOG", "at")) {
        const std::string line = std::format("File:{:<40} Size:{:7} Time:{:4.1f} Rate:{:7.3f} ({:7}b/{:7}t)\n", ptr<char>(name()), load_size(), rounded_up(seconds, 10), rounded_up(rate, 1000), read_so_far(1), read_so_far(2));
        files::write(line.data(), 1, uint32_t(line.size()), f);
        files::close(f);
    }
}
void expect_size() {                                 // as noted the last time
    std::string path = with_extension(ptr<char>(name()), "SIZ");
    File* const f = open_file(path.data(), "rb");
    if (!f) { load_size() = kUnknownSize; return; }
    read(*f, &load_size(), 1, 4);
    close_file(f);
}

// Copies the archive of a level from the disc: LEVELS\1BEACH\BEACH\LEVEL.TXT is in LEVELS\1BEACH\BEACH.GOB.
void copy_archive_of(const char* level) {
    const std::string path = ptr<char>(0x45a258) + std::string(level);
    use_copy_of_level((path.substr(0, path.rfind('\\')) + ".GOB").c_str());
}
void drop_loading_picture() { if (has_loading_picture()) release_pixels(loading_picture()); }
void read_beginning(LevelText& t) {                  // number and loading picture come first
    const auto next = [&] { keyword() = int8_t(next_keyword(t)); };
    next();
    if (keyword() == Id) { number() = uint16_t(read_number(t)); next(); }
    else number() = kNoNumber;
    if (keyword() == LoadScreen) {
        load_file(read_text(t), loading_picture());
        bar_place() = kBarOnPicture;
        has_loading_picture() = 1;
        if (int32_t v; read_number_if_any(t, v)) {
            bar_place().x = v;
            if (read_number_if_any(t, v)) bar_place().y = v;
        }
        next();
    }
    outside::begin_loading_picture();
    if (keyword() == Size) next();
}
} // namespace

uint32_t& in_level() { return ref<uint32_t>(0x5123e8); }
TextUse text_use() { return {ref<uint32_t>(0x45a364) != 0, ref<uint32_t>(0x45a148) != 0, 2}; }     // settings ReadBinaryText and WriteBinaryText
void end_loading() {
    ref<uint32_t>(0x446f10) = 0;                     // the picture is not shown any more
    drop_loading_pictures();
    note_loading();
}

void enter(char* level) {
    number() = kNoNumber;
    archive::close_all();
    outside::stop_track();
    in_level() = 1;
    name() = allocate(uint32_t(std::strlen(level)) + 1);
    std::strcpy(ptr<char>(name()), level);
    words::capitals(ptr<char>(name()));
    copy_archive_of(ptr<char>(name()));
    clear_scripts();
    clear_world();
    default_rules();
    camera_x() = camera_y() = 0;
    ambient() = {0xff, 0xff, 0xff};
    bar_place() = kUsualBar;
    has_loading_picture() = 0;
    pictures_shown() = 0;
    begin_count();

    LevelText& text = ref<LevelText>(0x512505);
    open_text(text, level, text_use());
    use_keywords(text, kLevelKeywords, kLevelKeywordCount);
    read_beginning(text);
    std::string state = level_state_file(number());
    File* const f = open_file(state.data(), "rb");
    if (number() == kNoNumber || !f) outside::read(text, false);
    else {                                           // the hero has been here
        log::info(log::Cat::Simulation, "found the state of the level: {}", state);
        drop_loading_picture();
        has_loading_picture() = 0;
        bar_place() = kUsualBar;
        outside::read(text, true);
        outside::read_state_from(*f);
        close_file(f);
        files::remove(state.c_str());
        tell_restored();
    }
    close_text(text);
    used_memory() = 0;
    outside::wait_after_loading();
    end_loading();
    drop_loading_picture();
    followed(0).value = to_guest(&object(0));
}
void leave() {
    outside::pause_sounds();
    outside::stop_track();
    for (uint32_t n = 0; n < kTiles; ++n) if (tile(n) != kNoNumber) { remove_picture(tile(n)); tile(n) = kNoNumber; }
    for (uint32_t n = 0; n < kMaps; ++n) if (Map& m = map_at(n); m.used) { release(m.cells); m.used = 0; }
    free_world();
    free_scripts();
    release(name());
    in_level() = 0;
    archive::close_all();
}
bool end() {
    if (!levels_are_ready()) return false;
    levels_are_ready() = 0;
    free_persistent_types();
    remove_files(level_state_folder() + "*.LVL");
    outside::end_sounds();
    end_cache();
    return true;
}

namespace {
void draw_step() {
    if (!pictures_shown()) {
        outside::make_buffer(uint32_t(view().width), uint32_t(view().height), kFirstPicture);
        outside::draw_to(kFirstPicture);
    }
    outside::keep_track_playing();
    outside::lock_screen_for_level();
    outside::follow_view();
    outside::draw_map();
    outside::draw_objects();
    outside::lock_screen();
    outside::paint();
    outside::unlock_screen();
    outside::empty_picture();
    outside::lock_screen();
    std::memset(ptr(ref<addr>(0x44704c) + ref<uint32_t>(0x447048) * kLastRow), 0, uint32_t(view().width) * 2);
    outside::unlock_screen();
    outside::draw_display();
    if (pictures_shown() == 2) outside::show_picture();
    else {
        if (pictures_shown() == 1) {                 // from now on without the buffer; an effect at this place has been taken out of the original
            outside::unlock_screen();
            outside::draw_to_screen();
            outside::lock_screen_for_level();
            outside::drop_buffer(kFirstPicture);
        }
        ++pictures_shown();
    }
    const During now(Moment::PictureDone);
    outside::unlock_screen();
}
void read_action_keys() {                            // whether Space or Enter has just been pressed
    uint32_t &space_before = ref<uint32_t>(0x5123ac), &enter_before = ref<uint32_t>(0x5123b4), &pressed = ref<uint32_t>(0x512410);
    const outside::Keys now = outside::keys();
    pressed = (now.space && !space_before) || (now.enter && !enter_before);
    space_before = now.space; enter_before = now.enter;
}
void forget_next_level() { if (next_level()) release(next_level()); }
void keep_state() {
    if (number() == kNoNumber) return;
    std::string path = level_state_file(number());
    File* const f = open_file(path.data(), "wb");
    if (!f) give_up("WLD: Unable to create level state file.");
    log::info(log::Cat::Simulation, "saving the level to {}", path);
    outside::write_state_to(*f);
    close_file(f);
}
void follow_wishes() {
    if (load_wanted() || quit_wanted() || next_level()) {
        outside::pause_sounds();
        outside::draw_to_screen();
        outside::stop_track();
    }
    if (save_wanted()) {
        forget_next_level();                         // so a level that begins in the same step does not begin
        outside::save(save_slot(), kSaveName, to_guest(&save_picture()));
        release_pixels(save_picture());
        save_wanted() = 0;
    }
    if (load_wanted()) {
        forget_next_level();
        outside::leave();
        outside::load(load_slot());
        load_wanted() = 0;
    }
    if (next_level()) {
        keep_state();
        outside::leave();
        outside::enter(next_level());
        release(next_level());
    }
}
uint32_t ticks_at(Moment m) { const During now(m); return outside::ticks(); }

bool dialog_for_saving(addr buffer) {
    outside::lock(buffer);
    outside::small_picture_of(buffer, save_picture());
    save_wanted() = outside::ask_where_to_save(save_picture(), to_guest(&save_slot()), kSaveName);
    if (!save_wanted()) release_pixels(save_picture());
    outside::unlock(buffer);
    return save_wanted();
}
bool dialog_for_loading(addr buffer) {
    const engine::Shared<Surface> picture;
    outside::lock(buffer);
    outside::small_picture_of(buffer, *picture);
    load_wanted() = outside::ask_what_to_load(*picture, to_guest(&load_slot()));
    release_pixels(*picture);
    outside::unlock(buffer);
    return load_wanted();
}
} // namespace

bool step() {
    const uint32_t start = ticks_at(Moment::StepBegins);
    draw_step();
    read_action_keys();
    outside::step_objects_and_scripts();
    if (film_wanted()) { outside::play_film(film()); film_wanted() = 0; }
    follow_wishes();
    ref<uint32_t>(0x512368) = 35;                    // nobody reads it
    while (ticks_at(Moment::StepWaits) - start < kTicksPerStep) {}
    return quit_wanted();
}

namespace {
void what_a_level_changes(const Call&, Outputs& out) { trial::add_what_scripts_change(out); trial::add_types(out); }
// Goes with them: 0x40b7b0 0x40b7bc 0x40b7c4 0x40b954 0x42b75c 0x42ba14 0x42bea0
constexpr Function kFunctions[] = {
    {.where = 0x428ff4, .name = "enter a level", .run = [](Call& c) { enter(ptr<char>(c.r.eax)); c.r.eax = 1; }, .prologue = 5,
     .outputs = [](const Call& c, Outputs& out) { what_a_level_changes(c, out); out.push_back(whole(c.r.eax)); }, .stops_clock = true},
    {.where = 0x4294b4, .name = "leave a level", .run = [](Call& c) { leave(); c.r.eax = 1; }, .prologue = 5, .outputs = what_a_level_changes, .stops_clock = true, .plays_sounds = true},
    {.where = 0x42a3f0, .name = "end of the levels", .run = [](Call& c) { c.r.eax = end(); }, .prologue = 6, .outputs = what_a_level_changes,
     .vary = trial::vary_end, .variations = 40, .probe = [](Call&, addr) {}},
    {.where = 0x42c008, .name = "expected size of a level", .run = [](Call&) { expect_size(); }, .prologue = 9, .result = 0},
    {.where = 0x4297d8, .name = "dialog for saving", .run = [](Call& c) { c.r.eax = dialog_for_saving(c.r.eax); }, .prologue = 6,
     .vary = trial::vary_dialog, .variations = 200, .probe = [](Call&, addr) {}, .only_trials = true},
    {.where = 0x42985c, .name = "dialog for loading", .run = [](Call& c) { c.r.eax = dialog_for_loading(c.r.eax); }, .prologue = 7,
     .vary = trial::vary_dialog, .variations = 200, .probe = [](Call&, addr) {}, .only_trials = true},
    {.where = 0x4298b8, .name = "dialog for options", .run = [](Call&) { outside::ask_for_options(); }, .prologue = 6, .result = 0,
     .vary = trial::vary_dialog, .variations = 20, .probe = [](Call&, addr) {}, .only_trials = true},
    {.where = 0x42b11c, .name = "step of a level", .run = [](Call& c) { c.r.eax = step(); }, .prologue = 7,
     .outputs = [](const Call&, Outputs& out) { if (const addr screen = ref<addr>(0x44704c)) out.push_back({screen + ref<uint32_t>(0x447048) * kLastRow, uint32_t(view().width) * 2}); }, .vary = trial::vary_step, .variations = 3000, .probe = [](Call&, addr) {}, .only_trials = true},
};
} // namespace
Functions play_functions() { return listed<kFunctions>(); }
} // namespace ijh::port::level
