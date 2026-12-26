// Smacker films with their sound. The pictures are due by the clock, whatever the sound does.
#include "audio/mixer.h"
#include "host/internal.h"
#include "video/smacker.h"
#include <algorithm>
#include <atomic>
#include <ctime>
#include <strings.h>
#include <utility>

namespace ijh::host {
namespace {
struct Film {
    std::unique_ptr<video::Smacker> movie;
    audio::Voice voice;
    double begin_ms = 0;
    bool started = false, new_palette = true;
};
std::unique_ptr<Film> g_film;
std::atomic<bool> g_playing{false};
double precise_ms() { return double(monotonic_ns()) / 1e6; }
} // namespace

std::optional<FilmInfo> open_film(std::string_view name) {
    constexpr std::string_view kIntro = "INTRO.SMK";
    if (options().skip_intro && name.size() >= kIntro.size() && strncasecmp(name.data() + name.size() - kIntro.size(), kIntro.data(), kIntro.size()) == 0) return {};
    std::string error;
    auto film = std::make_unique<Film>();
    film->movie = video::Smacker::open(host_path(name, false), error);
    if (!film->movie) { log::warn(log::Cat::Video, "{}: {}", name, error); return {}; }
    const auto& m = *film->movie;
    const auto& sound = m.audio();
    if (!sound.pcm.empty()) {
        auto& v = film->voice;
        v.data = reinterpret_cast<const uint8_t*>(sound.pcm.data()); v.bytes = uint32_t(sound.pcm.size() * 2);
        v.format = {sound.rate, sound.channels, 16}; v.rate = sound.rate; v.group = audio::Group::Voice;
        mixer().add(&v);
    }
    const FilmInfo info{uint32_t(m.width()), uint32_t(m.height()), uint32_t(m.frames()), uint32_t(m.frame_ms())};
    log::info(log::Cat::Video, "film {} {}x{}, {} pictures, {:.1f} ms each, {}", name, info.width, info.height, info.pictures, m.frame_ms(), sound.pcm.empty() ? "silent" : "with sound");
    film->movie->next();                                      // the palette is asked for before the first picture is
    g_film = std::move(film);
    g_playing = true;
    return info;
}
void close_film() {
    if (g_film) mixer().remove(&g_film->voice);
    g_film.reset();
    g_playing = false;
}
bool film_playing() { return g_playing; }
void set_film_level(uint32_t v) { if (g_film) { const auto l = mixer().lock(); g_film->voice.gain = std::min(float(v) / 32768.f, 2.f); } }
std::span<const uint8_t> film_pixels() { return g_film->movie->pixels(); }
std::span<const uint8_t, 768> film_palette() { return std::span<const uint8_t, 768>(g_film->movie->palette().data(), 768); }
bool film_palette_changed() { return g_film->new_palette; }
void begin_film() {
    Film& f = *g_film;
    if (std::exchange(f.started, true)) return;
    f.begin_ms = precise_ms();
    const auto l = mixer().lock();
    f.voice.playing = f.voice.data != nullptr;
}
uint32_t next_film_picture() {
    video::Smacker& m = *g_film->movie;
    m.next();
    g_film->new_palette = m.palette_changed();
    return uint32_t(m.index());
}
bool film_waits(uint32_t picture) {
    if (!g_film || !g_film->started) return false;
    const double left = g_film->begin_ms + picture * g_film->movie->frame_ms() - precise_ms();
    if (left <= 0) return false;
    const double nap = std::min(left, 20.0);                  // short, so that a key press ends the film at once
    const timespec t{0, long(nap * 1e6)};
    clock_nanosleep(CLOCK_MONOTONIC, 0, &t, nullptr);
    return left > nap;
}
} // namespace ijh::host
