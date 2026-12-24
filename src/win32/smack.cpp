// The nine Smacker functions of the film player at 0x427bc4. The game paints 8-bit pictures into the run format of its
// own sprite routine, so a picture must be written with the caller's pitch and nothing between the rows may change.
#include "audio/mixer.h"
#include "video/smacker.h"
#include "win32/internal.h"
#include "win32/pacing.h"
#include <atomic>
#include <mutex>

namespace ijh::win32 {
namespace {
struct Smack { // the documented head of RAD's structure
    uint32_t version, width, height, frames, ms_per_frame, type, largest[7], sizes[5], track_type[7], extra, new_palette;
    uint8_t palette[772];
    uint32_t palette_type, frame, frame_size, sound_size;
};
static_assert(offsetof(Smack, new_palette) == 0x68 && offsetof(Smack, palette) == 0x6c && offsetof(Smack, palette_type) == 0x370);
struct Film {
    std::unique_ptr<video::Smacker> movie;
    audio::Voice voice;
    addr buffer = 0; uint32_t left = 0, top = 0, pitch = 0, lines = 0;
    double begin_ms = 0; bool started = false;
};
std::unique_ptr<Film> g_film; // the game shows one at a time
std::atomic<bool> g_playing{false};

double precise_ms() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return double(t.tv_sec) * 1000 + double(t.tv_nsec) / 1e6; }

uint32_t SmackSoundUseMSS(uint32_t) { return 1; }
uint32_t SmackSoundCheck() { return 1; }
uint32_t SmackOpen(const char* name, uint32_t, uint32_t) {
    if (const std::string_view n = name; g_options.skip_intro && n.size() >= 9 && strncasecmp(n.data() + n.size() - 9, "INTRO.SMK", 9) == 0) return 0;
    std::string error;
    auto film = std::make_unique<Film>();
    film->movie = video::Smacker::open(host_path(name, false), error);
    if (!film->movie) { log::warn(Cat::Video, "{}: {}", name, error); return 0; }
    const auto& m = *film->movie;
    if (!m.audio().pcm.empty()) {
        auto& v = film->voice;
        v.data = reinterpret_cast<const uint8_t*>(m.audio().pcm.data()); v.bytes = uint32_t(m.audio().pcm.size() * 2);
        v.format = {m.audio().rate, m.audio().channels, 16}; v.rate = m.audio().rate; v.group = audio::Group::Voice;
        mixer().add(&v);
    }
    const addr a = alloc(sizeof(Smack));
    auto& s = ref<Smack>(a);
    s.version = 0x324b4d53; s.width = uint32_t(m.width()); s.height = uint32_t(m.height()); s.frames = uint32_t(m.frames()); s.ms_per_frame = uint32_t(m.frame_ms());
    log::info(Cat::Video, "film {} {}x{}, {} pictures, {:.1f} ms each, {}", name, s.width, s.height, s.frames, m.frame_ms(), m.audio().pcm.empty() ? "silent" : "with sound");
    film->movie->next();                        // the palette is read before the first SmackDoFrame
    std::memcpy(s.palette, film->movie->palette().data(), 768);
    s.new_palette = 1;
    g_film = std::move(film);
    g_playing = true;
    return a;
}
void SmackVolumePan(uint32_t, uint32_t, uint32_t volume, uint32_t) {
    if (!g_film) return;
    const auto l = mixer().lock();
    g_film->voice.gain = std::min(float(volume) / 32768.f, 2.f);
}
void SmackToBuffer(Smack*, uint32_t left, uint32_t top, uint32_t pitch, uint32_t height, addr buffer, uint32_t) {
    if (g_film) { g_film->buffer = buffer; g_film->left = left; g_film->top = top; g_film->pitch = pitch; g_film->lines = height; }
}
uint32_t SmackDoFrame(Smack*) {
    if (!g_film) return 0;
    Film& f = *g_film;
    const uint32_t w = uint32_t(f.movie->width()), h = uint32_t(f.movie->height()), shown = f.left < f.pitch ? std::min(w, f.pitch - f.left) : 0;
    for (uint32_t y = 0; y < h && y + f.top < f.lines; ++y)
        std::memcpy(ptr<uint8_t>(f.buffer) + (y + f.top) * f.pitch + f.left, f.movie->pixels().data() + size_t(y) * w, shown);
    if (!f.started) {
        f.started = true; f.begin_ms = precise_ms();
        const auto l = mixer().lock();
        f.voice.playing = f.voice.data != nullptr;
    }
    return 0;
}
void SmackNextFrame(Smack* s) {
    if (!g_film) return;
    video::Smacker& m = *g_film->movie;
    m.next();
    s->frame = uint32_t(m.index());
    s->new_palette = m.palette_changed();
    if (s->new_palette) std::memcpy(s->palette, m.palette().data(), 768);
}
// The caller asks in a loop until the picture is due, so sleeping here is invisible to it.
uint32_t SmackWait(const Smack* s) {
    if (!g_film || !g_film->started) return 0;
    const double left = g_film->begin_ms + s->frame * g_film->movie->frame_ms() - precise_ms();
    if (left <= 0) return 0;
    const double nap = std::min(left, 20.0);    // short, so that a key press ends the film at once
    const timespec t{0, long(nap * 1e6)};
    clock_nanosleep(CLOCK_MONOTONIC, 0, &t, nullptr);
    return left > nap;
}
void SmackClose(addr s) {
    if (g_film) mixer().remove(&g_film->voice);
    g_film.reset();
    g_playing = false;
    guest::free(s);
}
} // namespace

bool film_playing() { return g_playing; }
void register_smack() {
#define SMK(fn, bytes) export_symbol("smackw32", "_" #fn "@" #bytes, stdcall_thunk<fn>(#fn))
    SMK(SmackOpen, 12); SMK(SmackClose, 4); SMK(SmackDoFrame, 4); SMK(SmackNextFrame, 4); SMK(SmackSoundCheck, 0); SMK(SmackSoundUseMSS, 4); SMK(SmackToBuffer, 28);
    SMK(SmackVolumePan, 16); SMK(SmackWait, 4);
#undef SMK
}
} // namespace ijh::win32
