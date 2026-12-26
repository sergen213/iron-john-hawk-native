// The music tracks of the disc, as WAV files in the installation.
#include "audio/mixer.h"
#include "core/paths.h"
#include "host/internal.h"
#include <algorithm>
#include <cstring>
#include <fcntl.h>
#include <format>
#include <map>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace ijh::host {
namespace {
constexpr uint32_t kRate = 44100, kFrame = 4;                 // 16 bits, stereo
struct Track { const uint8_t* pcm = nullptr; uint32_t bytes = 0, ms = 0; };
std::map<int, Track> g_tracks;                                // mapped until the program ends
audio::Voice g_music;
bool g_open = false;

Track load(int n) {
    Track t;
    const auto file = resolve_nocase(options().game_dir, std::format("music/track{:02}.wav", n));
    const int fd = file ? ::open(file->c_str(), O_RDONLY | O_CLOEXEC) : -1;
    struct stat st{};
    if (fd >= 0 && fstat(fd, &st) == 0 && st.st_size > 44) {
        const size_t size = size_t(st.st_size);
        void* const m = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
        const auto* const p = static_cast<const uint8_t*>(m);
        if (m != MAP_FAILED) for (size_t at = 12; at + 8 <= size;) {
            uint32_t n_bytes; std::memcpy(&n_bytes, p + at + 4, 4);
            if (std::memcmp(p + at, "data", 4) == 0) { t.pcm = p + at + 8; t.bytes = uint32_t(std::min<size_t>(n_bytes, size - at - 8)); break; }
            at += 8 + size_t(n_bytes) + (n_bytes & 1);
        }
        t.ms = uint32_t(uint64_t(t.bytes) * 1000 / (kRate * kFrame));
    }
    if (fd >= 0) ::close(fd);
    return t;
}
} // namespace

void open_music() {
    if (std::exchange(g_open, true)) return;
    for (int n = kFirstTrack; n <= kLastTrack; ++n) g_tracks[n] = load(n);
    log::info(log::Cat::Audio, "{} of {} CD music tracks available", std::ranges::count_if(g_tracks, [](const auto& t) { return t.second.pcm; }), kLastTrack - kFirstTrack + 1);
    g_music.group = audio::Group::Music;
    mixer().add(&g_music);
}
uint32_t track_length(int track) { const auto it = g_tracks.find(track); return it == g_tracks.end() ? 0 : it->second.ms; }
void play_track(int track, uint32_t from_ms, uint32_t ms) {
    const auto it = g_tracks.find(track);
    if (it == g_tracks.end() || !it->second.pcm) return;
    const Track& t = it->second;
    const auto l = mixer().lock();
    g_music.data = t.pcm;
    g_music.bytes = uint32_t(std::min<uint64_t>(t.bytes, (uint64_t(from_ms) + ms) * kRate / 1000 * kFrame));
    g_music.format = {int(kRate), 2, 16}; g_music.rate = int(kRate);
    g_music.position = double(from_ms) * kRate / 1000;
    g_music.playing = true;
    log::debug(log::Cat::Audio, "music track {}", track);
}
void stop_music() { const auto l = mixer().lock(); g_music.playing = false; }
bool music_plays() { const auto l = mixer().lock(); return g_music.playing; }
void set_music_level(int v) { const auto l = mixer().lock(); g_music.gain = float(std::clamp(v, 0, 127)) / 127; }
} // namespace ijh::host
