// What the game asks of the machine (screens_platform.h, media_platform.h, system_platform.h), answered by src/host.
#include "core/log.h"
#include "host/host.h"
#include "port/media_platform.h"
#include "port/screens_platform.h"
#include "port/system_platform.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <thread>
#include <utility>

namespace ijh::port::platform {
using namespace guest;

// ---- pictures ----------------------------------------------------------------------------------------------------------------------------------------------
namespace {
struct Image {                            // what the address of a picture leads to
    addr pixels;
    int32_t w, h;
    uint32_t is_shown;
    addr next;                            // of the shown one: the picture that show() exchanges with it
    int pitch() const { return w * 2; }
    size_t bytes() const { return size_t(w) * size_t(h) * 2 + 64; }
};
Image& image(Picture p) { return ref<Image>(p); }
host::Frame frame(const Image& i) { return {ptr<uint8_t>(i.pixels), i.w, i.h, i.pitch(), 16}; }
Picture make_image(int w, int h, bool is_shown) {
    const Picture p = alloc(sizeof(Image));
    Image& i = image(p);
    i = {.pixels = 0, .w = w, .h = h, .is_shown = is_shown, .next = 0};
    i.pixels = alloc_pages(i.bytes());
    return p;
}
} // namespace
void start_screen() {}
Screen open_screen(int w, int h) {
    const Screen s{make_image(w, h, true), make_image(w, h, false)};
    image(s.shown).next = s.next;
    host::set_back_buffer(frame(image(s.next)));
    host::set_window_ready(true);
    log::info(log::Cat::Renderer, "the game's picture is {}x{}", w, h);
    return s;
}
void close_screen(Picture shown) {
    host::set_window_ready(false);
    host::set_back_buffer({});
    drop_picture(image(shown).next);
    drop_picture(shown);
}
Picture make_picture(int w, int h) { return make_image(w, h, false); }
void drop_picture(Picture p) {
    free_pages(image(p).pixels, image(p).bytes());
    guest::free(p);
}
Pixels lock(Picture p) { const Image& i = image(p); return {i.pixels, i.pitch(), i.w, i.h}; }
void unlock(Picture p) { if (image(p).is_shown) host::present(frame(image(p))); }
void show(Picture shown) {
    Image &i = image(shown), &next = image(i.next);
    std::swap(i.pixels, next.pixels);
    host::set_back_buffer(frame(next));
    host::present(frame(i));
    host::wait_for_monitor();
}
void copy(Picture to, Picture from, int w, int h) {
    const Image &t = image(to), &f = image(from);
    const int width = std::min({w, t.w, f.w}), height = std::min({h, t.h, f.h});
    for (int y = 0; y < height; ++y) std::memcpy(ptr(t.pixels + addr(y * t.pitch())), ptr(f.pixels + addr(y * f.pitch())), size_t(width) * 2);
    unlock(to);
}

// ---- mouse and keys -------------------------------------------------------------------------------------------------------------------------------------------
void open_mouse() { host::forget_motion(); }
void close_mouse() {}
Mouse read_mouse() { const host::Mouse m = host::take_mouse(); return {int16_t(m.dx), int16_t(m.dy), m.buttons[0], m.buttons[1]}; }
void open_keyboard() { host::keep_keys(true); }
void close_keyboard() { host::keep_keys(false); }
std::vector<Key> take_keys() {
    std::vector<Key> keys;
    for (const host::KeyChange& k : host::take_keys()) keys.push_back({k.code, k.down});
    return keys;
}
std::array<uint8_t, 256> held_keys() { return host::held_keys(); }
bool is_locked(Lock) { return false; }    // what is typed depends on the keys alone

// ---- settings and messages ---------------------------------------------------------------------------------------------------------------------------------------
namespace {
constexpr const char* kSettings = "IronJohn.INI";
int number(const std::optional<std::string>& v, int otherwise) { return v ? int(std::strtol(v->c_str(), nullptr, 10)) : otherwise; }
const char* text(addr a) { return ptr<const char>(a); }
} // namespace
std::string setting(const char* section, const char* name, const std::string& otherwise) {
    constexpr size_t kMost = 0x103;
    return host::read_setting(kSettings, section, name).value_or(otherwise).substr(0, kMost);
}
int setting(const char* section, const char* name, int otherwise) { return number(host::read_setting(kSettings, section, name), otherwise); }
int read_setting(addr section, addr key, int fallback, addr file) { return number(host::read_setting(text(file), text(section), text(key)), fallback); }
int read_setting_for_script(addr section, addr key, addr file) { return read_setting(section, key, 0, file); }
void write_setting(addr section, addr key, const char* value, addr file) { host::write_setting(text(file), text(section), text(key), value); }
std::string command_line() { return "IronJohn " + host::options().arguments; }
namespace {
int ask(const std::string& what, uint32_t kind) { return host::application().message_box(host::to_utf8(what), "Iron John Hawk", kind); }
} // namespace
void show_error(const std::string& what) { constexpr uint32_t kError = 0x10; ask(what, kError); }
bool ask_again(addr what) { constexpr uint32_t kRetryOrCancel = 0x15; constexpr int kCancel = 2; return ask(text(what), kRetryOrCancel) != kCancel; }

// ---- sounds --------------------------------------------------------------------------------------------------------------------------------------------------------
bool open_sound(Device& device) {
    std::string error;
    if (!host::open_sound(error)) log::warn(log::Cat::Audio, "no sound: {}", error);          // the game goes on, with the timing that its films and scripts have
    device = 1;
    return true;
}
void close_sound() { host::shutdown(); }
std::string sound_error() { return "it cannot be played"; }
void set_master_volume(Device, int v) { host::set_effects_level(v); }
Voice new_voice(Device) { const Voice v = host::new_voice(); host::reset_voice(v); return v; }
void free_voice(Voice v) { host::free_voice(v); }
bool set_wave(Voice v, addr file) { return file && host::set_wave(v, {ptr<uint8_t>(file), alloc_size(file)}); }
void set_samples(Voice v, addr data, uint32_t bytes, int rate) { host::set_sample_rate(v, rate); host::set_sample_format(v, 1, 8); host::set_samples(v, {ptr<uint8_t>(data), bytes}); }
void set_volume(Voice v, int volume) { host::set_volume(v, volume); }
void set_repeats(Voice v, int times) { host::set_repeats(v, times); }
int repeats_left(Voice v) { return host::repeats_left(v); }
void start(Voice v) { host::start(v); }
void pause(Voice v) { host::pause(v); }
void resume(Voice v) { host::resume(v); }
void stop(Voice v) { host::stop(v); }
Playing state(Voice v) { return Playing(host::state(v)); }

addr read_wave(addr path) {
    const auto file = host::host_path(text(path), false);
    std::error_code ec;
    const auto bytes = std::filesystem::file_size(file, ec);
    if (file.empty() || ec) return 0;
    const addr memory = alloc(std::max<size_t>(bytes, 1));
    if (memory && !std::ifstream(file, std::ios::binary).read(ptr<char>(memory), std::streamsize(bytes))) log::warn(log::Cat::Audio, "cannot read {}", file.string());
    return memory;
}
addr take_wave_memory(uint32_t bytes) { return alloc(bytes); }
void give_back_wave_memory(addr memory) {
    if (!memory) return;
    host::stop_voices_in(ptr<uint8_t>(memory), ptr<uint8_t>(memory) + alloc_size(memory));   // the scripts do not always stop a sound first (0x426dbc keeps finished ones)
    guest::free(memory);
}
uint32_t file_bytes(addr path) {
    std::error_code ec;
    const auto bytes = std::filesystem::file_size(host::host_path(text(path), false), ec);
    return ec ? 0 : uint32_t(bytes);
}

// ---- music ---------------------------------------------------------------------------------------------------------------------------------------------------------
Disc open_music() { host::open_music(); return 1; }
void close_music(Disc) { host::stop_music(); }
Music music_state(Disc) { return host::music_plays() ? Music::Playing : Music::Stopped; }
int music_tracks(Disc) { return host::kLastTrack; }
void play_track(Disc, int track) { host::play_track(track, 0, host::track_length(track)); }
void stop_music(Disc) { host::stop_music(); }
void set_music_volume(Disc, int v) { host::set_music_level(v); }

// ---- films, of which one plays at a time -----------------------------------------------------------------------------------------------------------------------------
namespace {
host::FilmInfo g_film{};
uint32_t g_picture = 0;
struct { addr pixels = 0; uint32_t left = 0, pitch = 0, lines = 0; } g_target;
} // namespace
Film open_film(addr path, bool) {
    const auto info = host::open_film(text(path));
    if (!info) return 0;
    g_film = *info; g_picture = 0; g_target = {};
    return 1;
}
void close_film(Film) { host::close_film(); }
FilmSize film_size(Film) { return {g_film.width, g_film.height, g_film.pictures}; }
void set_film_volume(Film, int v) { host::set_film_level(uint32_t(v)); }
void set_film_target(Film, addr pixels, uint32_t left, uint32_t pitch, uint32_t lines) { g_target = {pixels, left, pitch, lines}; }
bool draw_film(Film) {
    const uint32_t shown = g_target.left < g_target.pitch ? std::min(g_film.width, g_target.pitch - g_target.left) : 0;
    for (uint32_t y = 0; y < std::min(g_film.height, g_target.lines); ++y)
        std::memcpy(ptr<uint8_t>(g_target.pixels) + y * g_target.pitch + g_target.left, host::film_pixels().data() + size_t(y) * g_film.width, shown);
    host::begin_film();
    return true;
}
void next_picture(Film) { g_picture = host::next_film_picture(); }
bool film_waits(Film) { return host::film_waits(g_picture); }
bool has_new_palette(Film) { return host::film_palette_changed(); }
std::span<const uint8_t, 768> film_palette(Film) { return host::film_palette(); }

// ---- time, windows, files --------------------------------------------------------------------------------------------------------------------------------------------
void start_clock(int per_second, void (*tick)()) {
    host::set_clock_rate(per_second);
    host::start_clock();
    std::thread([tick] { host::run_clock(tick); }).detach();  // it ends with the game
}
void stop_clock() { host::stop_clock(); }
void handle_window_message() {}           // the application has the window
uint32_t claim_single_run(const char*) { return 1; }          // and sees to it that the game runs once
void end_single_run(uint32_t) {}

std::vector<Entry> list(const std::string& pattern) {
    std::vector<Entry> all;
    for (const host::Entry& e : host::list_files(pattern)) all.push_back({e.name, e.is_folder});
    return all;
}
std::string current_folder() { const std::string f = host::current_folder(); return f.empty() ? "C:\\IronJohn" : "C:\\IronJohn\\" + f; }
uint32_t free_space(char) { constexpr uint64_t kMost = 0xfffff000; return uint32_t(std::min(host::free_space(), kMost)); }
void on_window_message(Call& c) { c.r.eax = 0; }              // nobody sends any
} // namespace ijh::port::platform
