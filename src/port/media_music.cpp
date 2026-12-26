// Music from the game's disc: one track, played again and again. The start of the disc's folders belongs to it.
#include "core/log.h"
#include "port/media.h"
#include "port/media_calls.h"
#include "port/media_trial.h"
#include "port/resources_files.h"
#include <cstring>
#include <format>

namespace ijh::port::medium {
using namespace guest;
using platform::Music;
namespace {
constexpr int kNoTrack = -1;
constexpr int kFullVolume = 127, kSteps = 10;

bool without_sound() { return ref<uint32_t>(0x45a254); }
uint32_t& started() { return ref<uint32_t>(0x4468b8); }
uint32_t& paused() { return ref<uint32_t>(0x4468bc); }
int32_t& wanted_track() { return ref<int32_t>(0x4ee210); }
int32_t& present_track() { return ref<int32_t>(0x4ee214); }
platform::Disc& disc() { return ref<platform::Disc>(0x4ee218); }
uint8_t& volume_in_use() { return ref<uint8_t>(0x4ee21c); }
int music_volume() { return ref<int32_t>(0x459e2c); }        // the player's setting, 0 to 10

void remark(std::string_view text) { log::debug(log::Cat::Audio, "{}", text); }
int full_scale(int v) { return v * kFullVolume / kSteps; }
void use_volume(int v) {
    volume_in_use() = uint8_t(full_scale(v));
    platform::set_music_volume(disc(), volume_in_use());
}
} // namespace

bool start_music() {
    if (without_sound()) { disc() = 0; return false; }
    disc() = platform::open_music();
    if (disc() && platform::music_state(disc()) == Music::Failed) {
        platform::close_music(disc());
        disc() = 0;
        return false;
    }
    use_volume(music_volume());
    if (disc()) started() = 1;
    return true;
}
void end_music() {
    stop_music();
    if (!started()) return;
    started() = 0;
    if (disc()) platform::close_music(disc());
}
bool stop_music() {
    if (!started()) return false;
    if (wanted_track() != kNoTrack) platform::stop_music(disc());
    present_track() = wanted_track() = kNoTrack;
    return true;
}
bool pause_music() {
    if (!started()) return false;
    paused() = 1;
    if (wanted_track() != kNoTrack) platform::stop_music(disc());
    present_track() = kNoTrack;                               // so that it begins anew afterwards
    return true;
}
bool resume_music() {
    if (!started()) return false;
    paused() = 0;
    keep_music_playing(music_volume());
    return true;
}
void choose_track(int track) {
    if (!started()) return;
    const int tracks = platform::music_tracks(disc());
    wanted_track() = disc() && track >= 1 && tracks >= 2 && track <= tracks ? track : kNoTrack;
    remark(std::format("CD track {} of {}", wanted_track(), tracks));
}
void keep_music_playing(int volume) {
    if (without_sound() || paused() || !started() || !disc()) return;
    Music state = platform::music_state(disc());
    if (state == Music::Failed) { remark("the music has failed"); end_music(); return; }
    if (present_track() == wanted_track()) {
        if (wanted_track() != kNoTrack && state == Music::Stopped) {
            platform::play_track(disc(), wanted_track());
            use_volume(volume);
        } else if (volume_in_use() != full_scale(volume)) use_volume(volume);
        return;
    }
    if (present_track() > 0) {
        platform::stop_music(disc());
        state = platform::music_state(disc());
    }
    if (wanted_track() != kNoTrack && state == Music::Stopped) {
        platform::play_track(disc(), wanted_track());
        use_volume(volume);
        present_track() = wanted_track();
    } else {
        if (wanted_track() != kNoTrack) remark(std::format("CD track {} did not stop", present_track()));
        wanted_track() = present_track() = kNoTrack;
    }
}
// A mistake of the original: it reports a missing disc when there is one, so more than that never got into the log.
void report_music() { remark(without_sound() || !started() ? "no music" : "no handle for the music"); }

// ---- the disc ----------------------------------------------------------------------------------------------------------------
namespace {
constexpr const char* kHere = ".\\";
addr disc_folder() { return 0x45a258; }
addr second_folder() { return 0x45a36c; }
uint32_t& reads_from_disc() { return ref<uint32_t>(0x4468c0); }

struct Folder { char path[0x104]; };                          // where files are looked for
void add_folder(addr path) {
    int32_t& count = ref<int32_t>(0x4ee634);
    std::strcpy(ref<Folder>(0x4ee220 + addr(count++) * addr(sizeof(Folder))).path, ptr<const char>(path));
}
void wait_for_disc() {
    std::string file = ptr<const char>(disc_folder());
    if (!file.ends_with('\\')) file += '\\';
    file += "IRONJOHN.ICO";
    constexpr addr kAskAgain = 0x4068b0, kText = 0x44b634;    // a question with the answers Retry and Cancel; "The game CD is required ..."
    while (!files::exists(file.c_str())) if (!call(kAskAgain, {.eax = kText})) give_up("Game CD not available");
}
void start_disc() {
    constexpr addr kForgetArchives = 0x4078ec, kStartFolders = 0x418248, kStartCopies = 0x405990;
    call(kForgetArchives);
    call(kStartFolders);
    if (std::strcmp(ptr<const char>(second_folder()), kHere) != 0) add_folder(second_folder());
    if (std::strcmp(ptr<const char>(disc_folder()), kHere) != 0) {
        wait_for_disc();
        add_folder(disc_folder());
    }
    call(kStartCopies, {.edx = 1});
    reads_from_disc() = 1;
}
void end_disc() {
    if (!reads_from_disc()) return;
    reads_from_disc() = 0;
    constexpr addr kEndCopies = 0x405a84, kReportArchives = 0x407918;
    call(kEndCopies);
    call(kReportArchives);
}

// ---- the list of functions, with invented situations --------------------------------------------------------------------------
using Random = std::mt19937;
void situation(Random& r, Call& c) {
    const auto one_of = [&](std::initializer_list<int> v) { return v.begin()[r() % v.size()]; };
    ref<uint32_t>(0x45a254) = r() % 10 == 0;
    started() = r() % 10 != 0;
    paused() = r() % 6 == 0;
    disc() = started() || r() % 2 ? 5 : 0;
    wanted_track() = one_of({-1, 2, 3, 9, 10});
    present_track() = r() % 2 ? wanted_track() : one_of({-1, 2, 3, 0});
    ref<int32_t>(0x459e2c) = int(r() % 11);
    volume_in_use() = uint8_t(full_scale(int(r() % 11)));
    c.r.eax = r() % 11;
}
void folders(Random& r, Call&) {
    const char* const paths[] = {".\\", "D:\\", "C:\\IronJohn", "D:"};
    std::strcpy(ptr<char>(disc_folder()), paths[r() % 4]);
    std::strcpy(ptr<char>(second_folder()), paths[r() % 4]);
    ref<int32_t>(0x4ee634) = int(r() % 3);
    reads_from_disc() = r() % 2;
}
constexpr auto kProve = &trial::prove;
constexpr Function kFunctions[] = {
    {.where = 0x417ad0, .name = "start the music", .run = [](Call& c) { c.r.eax = start_music(); }, .prologue = 9, .vary_call = situation, .variations = 200, .prove = kProve},
    {.where = 0x417b74, .name = "end the music", .run = [](Call&) { end_music(); }, .prologue = 7, .result = 0, .vary_call = situation, .variations = 200, .prove = kProve},
    {.where = 0x417ba8, .name = "stop the music and forget it", .run = [](Call& c) { c.r.eax = stop_music(); }, .prologue = 7, .vary_call = situation, .variations = 100, .prove = kProve},
    {.where = 0x417bc0, .name = "stop the music", .run = [](Call& c) { c.r.eax = stop_music(); }, .prologue = 7, .vary_call = situation, .variations = 100, .prove = kProve},
    {.where = 0x417c04, .name = "pause the music", .run = [](Call& c) { c.r.eax = pause_music(); }, .prologue = 7, .vary_call = situation, .variations = 100, .prove = kProve},
    {.where = 0x417c60, .name = "resume the music", .run = [](Call& c) { c.r.eax = resume_music(); }, .prologue = 7, .vary_call = situation, .variations = 500, .prove = kProve},
    {.where = 0x417c88, .name = "keep the music playing", .run = [](Call& c) { keep_music_playing(int(c.r.eax)); }, .prologue = 5, .result = 0, .vary_call = situation, .variations = 2000, .prove = kProve},
    {.where = 0x417ea0, .name = "choose a track", .run = [](Call& c) { choose_track(int(c.r.eax)); }, .prologue = 8, .result = 0,
     .vary_call = [](Random& r, Call& c) { situation(r, c); c.r.eax = r() % 14 - 1; }, .variations = 500, .prove = kProve},
    {.where = 0x417f28, .name = "report on the music", .run = [](Call&) { report_music(); }, .prologue = 11, .result = 0, .vary_call = situation, .variations = 50, .prove = kProve},
    // Goes with them: 0x418144
    {.where = 0x417fd0, .name = "start the disc", .run = [](Call&) { start_disc(); }, .prologue = 8, .result = 0, .vary_call = folders, .variations = 200, .prove = kProve},
    {.where = 0x4180ac, .name = "end the disc", .run = [](Call&) { end_disc(); }, .prologue = 7, .result = 0, .vary_call = folders, .variations = 50, .prove = kProve},
};
} // namespace
std::span<const Function> music_functions() { return kFunctions; }
} // namespace ijh::port::medium
