// The parts of the Miles Sound System 3.6 the game imports: 16 samples, one timer that is the game's clock (72 Hz), CD music and the file helpers.
#include "reference/win32/files.h"
#include "reference/win32/internal.h"
#include <algorithm>
#include <cstring>

namespace fs = std::filesystem;
namespace ijh::win32 {
namespace {
enum : uint32_t { REDBOOK_ERROR = 0, REDBOOK_PLAYING = 1, REDBOOK_PAUSED = 2, REDBOOK_STOPPED = 3 };
constexpr uint32_t kDriver = 0x00d16001, kRedbook = 0x00cd0001;
addr g_error = 0;

void set_error(std::string_view s) {
    if (!g_error) g_error = alloc(256);
    const size_t n = std::min<size_t>(s.size(), 255);
    std::memcpy(ptr(g_error), s.data(), n);
    ptr<char>(g_error)[n] = 0;
}

uint32_t AIL_startup() { set_error(""); return 1; }
void AIL_shutdown() { host::shutdown(); }
addr AIL_last_error() { if (!g_error) set_error(""); return g_error; }
uint32_t AIL_get_preference(uint32_t) { return 0; }
uint32_t AIL_set_preference(uint32_t, uint32_t) { return 0; }
uint32_t AIL_waveOutOpen(uint32_t* driver, uint32_t, uint32_t, const void*) {
    std::string error;
    if (!host::open_sound(error)) log::warn(Cat::Audio, "no sound: {}", error); // the game goes on
    *driver = kDriver;
    return 0;
}
void AIL_set_digital_master_volume(uint32_t, uint32_t v) { host::set_effects_level(int(std::min(v, 127u))); }
void AIL_get_DirectSound_info(uint32_t, uint32_t* ds, uint32_t* buffer) { if (ds) *ds = 0; if (buffer) *buffer = 0; }

// ---- samples ----------------------------------------------------------------------------------------------
uint32_t AIL_allocate_sample_handle(uint32_t) { return host::new_voice(); }
void AIL_release_sample_handle(uint32_t h) { host::free_voice(h); }
void AIL_init_sample(uint32_t h) { host::reset_voice(h); }
uint32_t AIL_set_sample_file(uint32_t h, const uint8_t* file, int32_t) {
    if (file && host::set_wave(h, {file, alloc_size(to_guest(file))})) return 1;
    set_error("Unrecognized digital audio file type");
    return 0;
}
void AIL_set_sample_address(uint32_t h, const uint8_t* data, uint32_t bytes) { host::set_samples(h, {data, bytes}); }
void AIL_set_sample_type(uint32_t h, uint32_t format, uint32_t) { host::set_sample_format(h, format & 2 ? 2 : 1, format & 1 ? 16 : 8); }
void AIL_set_sample_playback_rate(uint32_t h, uint32_t rate) { host::set_sample_rate(h, int(rate)); }
void AIL_set_sample_volume(uint32_t h, uint32_t v) { host::set_volume(h, int(std::min(v, 127u))); }
void AIL_set_sample_loop_count(uint32_t h, uint32_t n) { host::set_repeats(h, int(n)); }
uint32_t AIL_sample_loop_count(uint32_t h) { return uint32_t(host::repeats_left(h)); }
void AIL_start_sample(uint32_t h) { host::start(h); }
void AIL_stop_sample(uint32_t h) { host::pause(h); }
void AIL_resume_sample(uint32_t h) { host::resume(h); }
void AIL_end_sample(uint32_t h) { host::stop(h); }
uint32_t AIL_sample_status(uint32_t h) { return uint32_t(host::state(h)); }

// ---- files and memory ----------------------------------------------------------------------------------------
addr AIL_mem_alloc_lock(uint32_t n) { return alloc(n); }
void AIL_mem_free_lock(addr p) {
    if (!p) return;
    host::stop_voices_in(ptr<uint8_t>(p), ptr<uint8_t>(p) + alloc_size(p)); // Miles never reads a freed buffer, because its callers stop first; the scripts do not always (0x426dbc keeps finished ones)
    guest::free(p);
}
uint32_t AIL_file_size(const char* name) {
    std::error_code ec;
    const auto n = fs::file_size(host::host_path(name, false), ec);
    if (ec) { set_error("File not found"); return 0; }
    return uint32_t(n);
}
addr AIL_file_read(const char* name, addr to) {
    const uint32_t f = file_open(name, 0x80000000, 3);
    if (f == kInvalidHandle) { set_error("File not found"); return 0; }
    const uint32_t n = AIL_file_size(name);
    if (!to || to == ~0u) to = alloc(n ? n : 1);
    if (to && file_read(f, ptr(to), n) != int64_t(n)) { set_error("File read error"); }
    handles().close(f);
    return to;
}

// ---- the timer: the game has one ---------------------------------------------------------------------------------
addr g_callback = 0;
uint32_t AIL_register_timer(addr callback) {
    g_callback = callback;
    static const addr entry = make_thunk("timer thread", [](Call& c) { host::run_clock([] { call(g_callback, {0}); }); c.r.eax = 0; }, 4);
    handles().close(create_thread(entry, 0, 0x10000, false, nullptr));
    return 0;
}
void AIL_set_timer_frequency(uint32_t, uint32_t hz) { host::set_clock_rate(int(hz)); }
void AIL_start_timer(uint32_t) { host::start_clock(); }
void AIL_release_timer_handle(uint32_t) { host::stop_clock(); }
void AIL_lock() { host::clock_mutex().lock(); }
void AIL_unlock() { host::clock_mutex().unlock(); }

// ---- CD music ----------------------------------------------------------------------------------------------------------
// Where a track starts on the disc does not matter, only that it can be found again.
constexpr uint32_t kTrackRoom = 100'000'000;
uint32_t AIL_redbook_open(uint32_t) { host::open_music(); return kRedbook; }
void AIL_redbook_close(uint32_t) { host::stop_music(); }
uint32_t AIL_redbook_tracks(uint32_t) { return host::kLastTrack; }
void AIL_redbook_track_info(uint32_t, uint32_t track, uint32_t* start, uint32_t* end) {
    const uint32_t ms = track <= uint32_t(host::kLastTrack) ? host::track_length(int(track)) : 0;
    *start = ms ? track * kTrackRoom : 0;
    *end = *start + ms;
}
uint32_t AIL_redbook_status(uint32_t) { return host::music_plays() ? REDBOOK_PLAYING : REDBOOK_STOPPED; }
uint32_t AIL_redbook_play(uint32_t, uint32_t start, uint32_t end) {
    const int track = int(start / kTrackRoom);
    if (!host::track_length(track)) return 0;
    host::play_track(track, start % kTrackRoom, end - start);
    return 1;
}
void AIL_redbook_stop(uint32_t) { host::stop_music(); }
uint32_t AIL_redbook_set_volume(uint32_t, uint32_t v) { host::set_music_level(int(std::min(v, 127u))); return v; }
} // namespace

void register_miles() {
#define AIL(fn, bytes) export_symbol("mss32", "_" #fn "@" #bytes, stdcall_thunk<fn>(#fn))
    AIL(AIL_startup, 0); AIL(AIL_shutdown, 0); AIL(AIL_last_error, 0); AIL(AIL_get_preference, 4); AIL(AIL_set_preference, 8); AIL(AIL_waveOutOpen, 16);
    AIL(AIL_set_digital_master_volume, 8); AIL(AIL_get_DirectSound_info, 12);
    AIL(AIL_allocate_sample_handle, 4); AIL(AIL_release_sample_handle, 4); AIL(AIL_init_sample, 4); AIL(AIL_set_sample_file, 12); AIL(AIL_set_sample_address, 12);
    AIL(AIL_set_sample_type, 12); AIL(AIL_set_sample_playback_rate, 8); AIL(AIL_set_sample_volume, 8); AIL(AIL_set_sample_loop_count, 8); AIL(AIL_sample_loop_count, 4);
    AIL(AIL_start_sample, 4); AIL(AIL_stop_sample, 4); AIL(AIL_resume_sample, 4); AIL(AIL_end_sample, 4); AIL(AIL_sample_status, 4);
    AIL(AIL_mem_alloc_lock, 4); AIL(AIL_mem_free_lock, 4); AIL(AIL_file_size, 4); AIL(AIL_file_read, 8);
    AIL(AIL_register_timer, 4); AIL(AIL_set_timer_frequency, 8); AIL(AIL_start_timer, 4); AIL(AIL_release_timer_handle, 4); AIL(AIL_lock, 0); AIL(AIL_unlock, 0);
    AIL(AIL_redbook_open, 4); AIL(AIL_redbook_close, 4); AIL(AIL_redbook_tracks, 4); AIL(AIL_redbook_track_info, 16); AIL(AIL_redbook_status, 4); AIL(AIL_redbook_play, 12);
    AIL(AIL_redbook_stop, 4); AIL(AIL_redbook_set_volume, 8);
#undef AIL
}
} // namespace ijh::win32
