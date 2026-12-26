// The parts of the Miles Sound System 3.6 the game imports, on top of our mixer: 16 samples, one timer that is the
// game's clock (72 Hz), CD music and the file helpers.
#include "audio/mixer.h"
#include "core/paths.h"
#include "win32/internal.h"
#include "win32/files.h"
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <fcntl.h>
#include <map>
#include <mutex>
#include <set>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
namespace ijh::win32 {
namespace {
enum : uint32_t { SMP_FREE = 1, SMP_DONE = 2, SMP_PLAYING = 4, SMP_STOPPED = 8 };
enum : uint32_t { REDBOOK_ERROR = 0, REDBOOK_PLAYING = 1, REDBOOK_PAUSED = 2, REDBOOK_STOPPED = 3 };
constexpr uint32_t kDriver = 0x00d16001, kRedbook = 0x00cd0001;
constexpr int kFirstTrack = 2, kTracks = 10;    // track 1 is the data track

audio::Mixer g_mixer;
bool g_open = false;
struct Sample { audio::Voice voice; bool stopped = false; };
std::mutex g_samples_mutex;                     // the set; the voices belong to the mixer's lock
std::map<uint32_t, std::unique_ptr<Sample>> g_samples;
uint32_t g_next_sample = 0x00a50001;
std::atomic<int> g_master{127};
addr g_error = 0;

Sample* sample(uint32_t h) { std::lock_guard l(g_samples_mutex); const auto it = g_samples.find(h); return it == g_samples.end() ? nullptr : it->second.get(); }
void set_error(std::string_view s) {
    if (!g_error) g_error = alloc(256);
    const size_t n = std::min<size_t>(s.size(), 255);
    std::memcpy(ptr(g_error), s.data(), n);
    ptr<char>(g_error)[n] = 0;
}

uint32_t AIL_startup() { set_error(""); return 1; }
void AIL_shutdown() { shutdown_audio(); }
addr AIL_last_error() { if (!g_error) set_error(""); return g_error; }
uint32_t AIL_get_preference(uint32_t) { return 0; }
uint32_t AIL_set_preference(uint32_t, uint32_t) { return 0; }
uint32_t AIL_waveOutOpen(uint32_t* driver, uint32_t, uint32_t, const void*) {
    if (!g_open) {
        std::string error;
        g_mixer.set_volumes({g_options.master_volume, g_options.music_volume, g_options.effects_volume, g_options.voice_volume});
        g_open = g_mixer.open(g_options.audio_device, error);
        // Without a sound device the game must still run and keep its films' and scripts' timing.
        if (!g_open) log::warn(Cat::Audio, "no sound: {}", error);
    }
    *driver = kDriver;
    return 0;
}
void AIL_set_digital_master_volume(uint32_t, uint32_t v) { g_master = int(std::min(v, 127u)); g_mixer.set_guest_volume(audio::Group::Effects, float(g_master) / 127); g_mixer.set_guest_volume(audio::Group::Voice, float(g_master) / 127); }
void AIL_get_DirectSound_info(uint32_t, uint32_t* ds, uint32_t* buffer) { if (ds) *ds = 0; if (buffer) *buffer = 0; }

// ---- samples ----------------------------------------------------------------------------------------------
uint32_t AIL_allocate_sample_handle(uint32_t) {
    auto s = std::make_unique<Sample>();
    g_mixer.add(&s->voice);
    std::lock_guard l(g_samples_mutex);
    const uint32_t h = g_next_sample++;
    g_samples[h] = std::move(s);
    return h;
}
void AIL_release_sample_handle(uint32_t h) {
    std::unique_ptr<Sample> s;
    { std::lock_guard l(g_samples_mutex); const auto it = g_samples.find(h); if (it == g_samples.end()) return; s = std::move(it->second); g_samples.erase(it); }
    g_mixer.remove(&s->voice);
}
void AIL_init_sample(uint32_t h) {
    if (Sample* s = sample(h)) { const auto l = g_mixer.lock(); s->voice = {}; s->voice.rate = 11025; s->voice.format = {11025, 1, 8}; s->stopped = false; }
}
uint32_t AIL_set_sample_file(uint32_t h, const uint8_t* file, int32_t) {
    Sample* s = sample(h);
    if (!s || !file) return 0;
    const auto word = [&](size_t at) { uint32_t v; std::memcpy(&v, file + at, 4); return v; };
    const uint32_t room = uint32_t(std::min<size_t>(alloc_size(to_guest(file)), 0x7fffffff));
    if (std::memcmp(file, "RIFF", 4) != 0 || std::memcmp(file + 8, "WAVE", 4) != 0) { set_error("Unrecognized digital audio file type"); return 0; }
    const uint32_t end = std::min(room, word(4) + 8);
    audio::Voice v;
    v.group = audio::Group::Effects;
    bool format = false;
    for (uint64_t at = 12; at + 8 <= end;) {
        const uint32_t n = word(at + 4);
        if (std::memcmp(file + at, "fmt ", 4) == 0 && n >= 16 && at + 24 <= end) {
            const uint32_t kind = word(at + 8), rate = word(at + 12), bits = word(at + 20) >> 16;
            format = (kind & 0xffff) == 1 && (bits == 8 || bits == 16) && rate && ((kind >> 16) == 1 || (kind >> 16) == 2);
            v.format = {int(rate), int(kind >> 16), int(bits)};
            v.rate = int(rate);
        } else if (std::memcmp(file + at, "data", 4) == 0) { v.data = file + at + 8; v.bytes = uint32_t(std::min<uint64_t>(n, end - at - 8)); break; }
        at += 8 + uint64_t(n) + (n & 1);
    }
    if (!format || !v.data) { set_error("Unsupported sound format"); return 0; }
    const auto l = g_mixer.lock();
    v.gain = s->voice.gain;
    s->voice = v;
    return 1;
}
void AIL_set_sample_address(uint32_t h, const uint8_t* data, uint32_t bytes) {
    if (Sample* s = sample(h)) { const auto l = g_mixer.lock(); s->voice.data = data; s->voice.bytes = bytes; s->voice.group = audio::Group::Voice; } // only speech is played this way (0x426dfc)
}
void AIL_set_sample_type(uint32_t h, uint32_t format, uint32_t) {
    if (Sample* s = sample(h)) { const auto l = g_mixer.lock(); s->voice.format.channels = format & 2 ? 2 : 1; s->voice.format.bits = format & 1 ? 16 : 8; }
}
void AIL_set_sample_playback_rate(uint32_t h, uint32_t rate) { if (Sample* s = sample(h)) { const auto l = g_mixer.lock(); s->voice.rate = int(rate); } }
void AIL_set_sample_volume(uint32_t h, uint32_t v) { if (Sample* s = sample(h)) { const auto l = g_mixer.lock(); s->voice.gain = float(std::min(v, 127u)) / 127; } }
void AIL_set_sample_loop_count(uint32_t h, uint32_t n) { if (Sample* s = sample(h)) { const auto l = g_mixer.lock(); s->voice.plays = int(n); } }
uint32_t AIL_sample_loop_count(uint32_t h) { Sample* s = sample(h); if (!s) return 0; const auto l = g_mixer.lock(); return uint32_t(s->voice.plays); }
void AIL_start_sample(uint32_t h) { if (Sample* s = sample(h)) { const auto l = g_mixer.lock(); s->voice.position = 0; s->voice.playing = true; s->stopped = false; } }
void AIL_stop_sample(uint32_t h) { if (Sample* s = sample(h)) { const auto l = g_mixer.lock(); if (s->voice.playing) { s->voice.playing = false; s->stopped = true; } } }
void AIL_resume_sample(uint32_t h) { if (Sample* s = sample(h)) { const auto l = g_mixer.lock(); if (s->stopped) { s->voice.playing = true; s->stopped = false; } } }
void AIL_end_sample(uint32_t h) { if (Sample* s = sample(h)) { const auto l = g_mixer.lock(); s->voice.playing = false; s->stopped = false; } }
struct Voices { std::vector<std::pair<uint32_t, Sample>> samples; uint32_t next; };
uint32_t AIL_sample_status(uint32_t h) {
    Sample* s = sample(h);
    if (!s) return SMP_FREE;
    const auto l = g_mixer.lock();
    return s->voice.playing ? SMP_PLAYING : s->stopped ? SMP_STOPPED : SMP_DONE;
}

// ---- files and memory ----------------------------------------------------------------------------------------
addr AIL_mem_alloc_lock(uint32_t n) { return alloc(n); }
void AIL_mem_free_lock(addr p) {
    if (!p) return;
    { // Miles never reads a freed buffer either, because its callers stop first; the scripts do not always (0x426dbc keeps finished ones)
        const std::lock_guard l(g_samples_mutex);
        const auto k = g_mixer.lock();
        const uint8_t* from = ptr<uint8_t>(p);
        const uint8_t* to = from + alloc_size(p);
        for (auto& [_, s] : g_samples) if (s->voice.data >= from && s->voice.data < to) { s->voice.playing = false; s->stopped = false; }
    }
    guest::free(p);
}
uint32_t AIL_file_size(const char* name) {
    std::error_code ec;
    const auto n = fs::file_size(host_path(name, false), ec);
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

// ---- timers --------------------------------------------------------------------------------------------------------
struct Timer { addr callback = 0; int64_t period_ns = 0; bool running = false, released = false; };
std::mutex g_timer_mutex;
std::condition_variable g_timer_cv;
Timer g_timer;                                  // the game has one
std::recursive_mutex g_ail_lock;                // AIL_lock keeps timer callbacks out
std::atomic<uint64_t> g_timer_ticks{0};
std::atomic<int64_t> g_tick_time{0};            // monotonic nanoseconds at which the last tick was due
std::condition_variable g_tick_cv;

int64_t monotonic() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1'000'000'000LL + t.tv_nsec; }
void timer_thread(Call& c) {
    int64_t due = 0;
    for (;;) {
        addr callback;
        int64_t period;
        {
            std::unique_lock l(g_timer_mutex);
            while (!g_timer.running && !g_timer.released && !has_exited()) { g_timer_cv.wait_for(l, std::chrono::milliseconds(100)); due = 0; }
            if (g_timer.released || has_exited()) break;
            callback = g_timer.callback; period = g_timer.period_ns;
        }
        const int64_t now = monotonic();
        if (!due) due = now;
        due += period;
        // After a suspended system or a stopped debugger the game must not race through the lost time.
        if (now - due > 250'000'000) { log::debug(Cat::Timing, "clock skipped {} ms", (now - due) / 1'000'000); due = now; }
        const timespec t{time_t(due / 1'000'000'000), long(due % 1'000'000'000)};
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, nullptr);
        if (has_exited()) break;
        if (g_clock_held.load(std::memory_order_acquire)) { due = 0; continue; }
        {
            std::lock_guard l(g_ail_lock);
            call(callback, {0});
        }
        g_tick_time = due;
        { std::lock_guard l(g_timer_mutex); ++g_timer_ticks; }
        g_tick_cv.notify_all();
    }
    c.r.eax = 0;
}
uint32_t AIL_register_timer(addr callback) {
    { std::lock_guard l(g_timer_mutex); g_timer = {callback, 1'000'000'000 / 200, false, false}; }
    static const addr entry = make_thunk("timer thread", &timer_thread, 4);
    const uint32_t h = create_thread(entry, 0, 0x10000, false, nullptr);
    handles().close(h);
    return 0;
}
void AIL_set_timer_frequency(uint32_t, uint32_t hz) { std::lock_guard l(g_timer_mutex); if (hz) g_timer.period_ns = 1'000'000'000 / hz; }
void AIL_start_timer(uint32_t) { { std::lock_guard l(g_timer_mutex); g_timer.running = true; } g_timer_cv.notify_all(); }
void AIL_release_timer_handle(uint32_t) { { std::lock_guard l(g_timer_mutex); g_timer.released = true; g_timer.running = false; } g_timer_cv.notify_all(); }
void AIL_lock() { g_ail_lock.lock(); }
void AIL_unlock() { g_ail_lock.unlock(); }

// ---- CD music ----------------------------------------------------------------------------------------------------------
struct Track { const uint8_t* map = nullptr; size_t size = 0; const uint8_t* pcm = nullptr; uint32_t bytes = 0, rate = 44100, channels = 2; uint32_t start_ms = 0, ms = 0; };
std::map<int, Track> g_cd;
audio::Voice g_music;
bool g_cd_open = false, g_cd_paused = false;
int g_cd_volume = 127;

void open_cd() {
    if (std::exchange(g_cd_open, true)) return;
    uint32_t position = 4'000'000;               // where track 2 starts on the disc does not matter, only that ranges do not overlap
    for (int n = kFirstTrack; n <= kTracks; ++n) {
        Track t;
        t.start_ms = position;
        const auto file = resolve_nocase(g_options.game_dir, std::format("music/track{:02}.wav", n));
        const int fd = file ? ::open(file->c_str(), O_RDONLY | O_CLOEXEC) : -1;
        struct stat st{};
        if (fd >= 0 && fstat(fd, &st) == 0 && st.st_size > 44) {
            void* m = mmap(nullptr, size_t(st.st_size), PROT_READ, MAP_PRIVATE, fd, 0);
            if (m != MAP_FAILED) {
                t.map = static_cast<const uint8_t*>(m); t.size = size_t(st.st_size);
                for (size_t at = 12; at + 8 <= t.size;) {
                    uint32_t len; std::memcpy(&len, t.map + at + 4, 4);
                    if (std::memcmp(t.map + at, "data", 4) == 0) { t.pcm = t.map + at + 8; t.bytes = uint32_t(std::min<size_t>(len, t.size - at - 8)); break; }
                    at += 8 + size_t(len) + (len & 1);
                }
                t.ms = uint32_t(uint64_t(t.bytes) * 1000 / (44100 * 4));
            }
        }
        if (fd >= 0) ::close(fd);
        position += t.ms + 1000;
        g_cd[n] = t;
    }
    const auto found = std::ranges::count_if(g_cd, [](const auto& t) { return t.second.pcm != nullptr; });
    log::info(Cat::Audio, "{} of {} CD music tracks available", found, kTracks - kFirstTrack + 1);
    g_music.group = audio::Group::Music;
    g_mixer.add(&g_music);
}
uint32_t AIL_redbook_open(uint32_t) { open_cd(); return kRedbook; }
void AIL_redbook_close(uint32_t) { const auto l = g_mixer.lock(); g_music.playing = false; }
uint32_t AIL_redbook_tracks(uint32_t) { return kTracks; }
void AIL_redbook_track_info(uint32_t, uint32_t track, uint32_t* start, uint32_t* end) {
    const auto it = g_cd.find(int(track));
    *start = it == g_cd.end() ? 0 : it->second.start_ms;
    *end = it == g_cd.end() ? 0 : it->second.start_ms + it->second.ms;
}
uint32_t AIL_redbook_status(uint32_t) { const auto l = g_mixer.lock(); return g_music.playing ? REDBOOK_PLAYING : g_cd_paused ? REDBOOK_PAUSED : REDBOOK_STOPPED; }
uint32_t AIL_redbook_play(uint32_t, uint32_t start, uint32_t end) {
    for (const auto& [n, t] : g_cd) {
        if (!t.pcm || start < t.start_ms || start >= t.start_ms + t.ms) continue;
        const auto l = g_mixer.lock();
        g_music.data = t.pcm;
        g_music.bytes = uint32_t(std::min<uint64_t>(t.bytes, uint64_t(end - t.start_ms) * 44100 / 1000 * 4));
        g_music.format = {44100, 2, 16}; g_music.rate = 44100;
        g_music.position = double(start - t.start_ms) * 44.1;
        g_music.playing = true; g_cd_paused = false;
        log::debug(Cat::Audio, "music track {}", n);
        return 1;
    }
    return 0;
}
void AIL_redbook_stop(uint32_t) { const auto l = g_mixer.lock(); g_music.playing = false; g_cd_paused = false; }
uint32_t AIL_redbook_set_volume(uint32_t, uint32_t v) { const auto l = g_mixer.lock(); g_cd_volume = int(std::min(v, 127u)); g_music.gain = float(g_cd_volume) / 127; return v; }
} // namespace

std::atomic<bool> g_clock_held{false};
void hold_clock(bool on) { g_clock_held.store(on, std::memory_order_release); }
uint64_t clock_ticks() { return g_timer_ticks; }
int64_t tick_time() { return g_tick_time; }
void wait_tick() {
    std::unique_lock l(g_timer_mutex);
    const uint64_t before = g_timer_ticks;
    while (g_timer_ticks == before && g_timer.running && !has_exited()) g_tick_cv.wait_for(l, std::chrono::milliseconds(50));
}
std::shared_ptr<const void> voices() {
    auto v = std::make_shared<Voices>();
    std::lock_guard l(g_samples_mutex);
    const auto k = g_mixer.lock();
    for (const auto& [h, s] : g_samples) v->samples.emplace_back(h, *s);
    v->next = g_next_sample;
    return v;
}
void set_voices(const std::shared_ptr<const void>& to) {
    const auto& v = *static_cast<const Voices*>(to.get());
    std::lock_guard l(g_samples_mutex);
    for (const auto& [_, s] : g_samples) g_mixer.remove(&s->voice);
    g_samples.clear();
    for (const auto& [h, s] : v.samples) g_mixer.add(&(g_samples[h] = std::make_unique<Sample>(s))->voice);
    g_next_sample = v.next;
}
audio::Mixer& mixer() { return g_mixer; }
void set_volumes(int master, int music, int effects, int voice) { g_mixer.set_volumes({master, music, effects, voice}); }
void set_audio_paused(bool p) { g_mixer.set_paused(p); }
void shutdown_audio() { if (std::exchange(g_open, false)) g_mixer.close(); }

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
