// Operations of the scripts for text, pictures, buffers, sound, films, dialogs and the end of a level.
#include "port/script.h"
#include "port/script_engine.h"
#include "port/script_math.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace ijh::port::script {
namespace {
uint32_t wide(int v) { return uint32_t(v); }
int half(int v) { return int16_t(v) / 2; }

// Free slots form a list through their first word.
constexpr uint16_t kNoSlot = 0xffff;
struct Slots { addr first_free, slots; uint32_t bytes; };
constexpr Slots kPictures{0x50e5aa, 0x4eefc0, sizeof(PictureSlot)}, kBuffers{0x50e5a4, 0x50d6a0, sizeof(Buffer)}, kSounds{0x50e5a6, 0x50d7e0, 2};
addr at(const Slots& s, uint16_t n) { return s.slots + n * s.bytes; }
uint16_t& first_free(const Slots& s) { return ref<uint16_t>(s.first_free); }
uint16_t take(const Slots& s) { const uint16_t n = first_free(s); first_free(s) = ref<uint16_t>(at(s, n)); return n; }
void put_back(const Slots& s, uint16_t n) { ref<uint16_t>(at(s, n)) = first_free(s); first_free(s) = n; }

// ---- pictures ------------------------------------------------------------------------------------------------------
PictureSlot& picture(uint16_t n) { return ref<PictureSlot>(at(kPictures, n)); }
addr address(const Picture& p) { return guest::to_guest(&p); }
void load_picture(Step& s) {              // good, slot, name
    const int name = s.value(4);
    uint32_t good = 0;
    {
        const Text t(s, name, 5);
        const engine::Shared<Picture> loaded;
        if (first_free(kPictures) != kNoSlot && (good = engine::call(0x42f5b0, {.eax = t.at(), .edx = loaded.at()}))) {
            s.slot = take(kPictures);
            PictureSlot& p = picture(s.slot);
            const uint32_t bytes = uint32_t(std::strlen(t.get())) + 1;
            p.name.value = engine::take_memory(bytes);
            std::memcpy(p.name.get(), t.get(), bytes);
            p.picture = *loaded;
            s.set(3, s.slot);
        }
    }
    s.set(2, int(good));
}
void drop_picture(Step& s) {
    s.slot = uint16_t(s.value(1));
    PictureSlot& p = picture(s.slot);
    engine::call(0x42f718, {.eax = address(p.picture)});
    engine::call(0x40b8f8, {.eax = guest::to_guest(&p.name)});
    put_back(kPictures, s.slot);
}
void draw_picture(Step& s) {
    const int x = s.value(1), y = s.value(2);
    s.slot = uint16_t(s.value(3));
    engine::draw_picture(x, y, address(picture(s.slot).picture));
}

// ---- text --------------------------------------------------------------------------------------------------------------
enum { ScreenFont, TitleFont };
constexpr int kScreenWidth = 640, kDefaultLine = 300;
int font_height(addr font) { return ref<uint8_t>(font); }
void get_font_height(Step& s) { s.set(1, font_height(engine::font(s.value(2)))); }
void get_width(Step& s) { if (const Text t(s, s.value(3), 4); t) s.set(2, engine::text_width(t.at(), engine::font(ScreenFont))); }
void get_width_in_font(Step& s) {
    const int font = s.value(3);
    if (const Text t(s, s.value(4), 5); t) s.set(2, engine::text_width(t.at(), engine::font(font)));
}
void draw_title(Step& s) {
    const int y = s.value(3);
    Text t(s, s.value(4), 5);
    if (!t) return;
    t.upper_case();
    engine::remark("a script draws in a font of variable width");
    const addr font = engine::font(TitleFont);
    engine::draw_text(half(kScreenWidth - engine::text_width(t.at(), font)), y ? y : kDefaultLine, t.at(), font);
}
void draw_title_in_box(Step& s) {
    int y = s.value(2);
    Text t(s, s.value(3), 4);
    if (!t) return;
    t.upper_case();
    if (!y) y = kDefaultLine;
    const addr font = engine::font(TitleFont);
    const int width = engine::text_width(t.at(), font), x = half(kScreenWidth - width);
    const int16_t left = int16_t(x - 10), top = int16_t(y - 5), right = int16_t(left + engine::text_width(t.at(), font) + 20), bottom = int16_t(top + font_height(font) + 7);
    engine::draw_box(left, top, int16_t(right - left), int16_t(bottom - top), engine::color(10, 10, 31));
    const uint16_t light = engine::color(15, 15, 30), dark = engine::color(3, 3, 8), edge = engine::color(0, 0, 0);
    engine::draw_line(left, int16_t(top + 1), right, int16_t(top + 1), light);
    engine::draw_line(int16_t(right - 1), top, int16_t(right - 1), bottom, light);
    engine::draw_line(left, int16_t(bottom - 1), right, int16_t(bottom - 1), dark);
    engine::draw_line(int16_t(left + 1), top, int16_t(left + 1), bottom, dark);
    engine::draw_line(left, top, right, top, edge);
    engine::draw_line(left, bottom, right, bottom, edge);
    engine::draw_line(left, top, left, bottom, edge);
    engine::draw_line(right, top, right, bottom, edge);
    engine::draw_text(x, y, t.at(), font);
}
template <bool Centered> void draw_in_font(Step& s) {
    int x = s.value(2);
    const int y = s.value(3), font = s.value(4);
    const Text t(s, s.value(5), 6);
    if (!t) return;
    if (Centered) x = half(x - engine::text_width(t.at(), engine::font(font)));     // as in the original: not around x, but around x / 2
    engine::draw_text(x, y, t.at(), engine::font(font));
}

// ---- drawing ---------------------------------------------------------------------------------------------------------------
void draw_line(Step& s) {
    const int x = s.value(1), y = s.value(2), x1 = s.value(3);
    engine::draw_line(x, y, x1, s.value(4), uint16_t(s.word(5)));
}
void draw_box(Step& s) {
    const int x = s.value(1), y = s.value(2), w = s.value(3);
    engine::draw_box(x, y, w, s.value(4), uint16_t(s.word(5)));
}
template <addr Function> void just(Step&) { engine::call(Function); }
constexpr addr kLockScreen = 0x42d17c, kUnlockScreen = 0x42ee94, kLockBuffer = 0x42ede4, kUnlockBuffer = 0x42ee9c;
Buffer& buffer(uint16_t n) { return ref<Buffer>(at(kBuffers, n)); }
void create_buffer(Step& s) {             // count, good, slot, width, height
    if (first_free(kBuffers) == kNoSlot) return;
    s.slot = take(kBuffers);
    const uint32_t width = s.word(1) < 3 ? 640 : wide(s.full_value(4)), height = s.word(1) < 4 ? 400 : wide(s.full_value(5));
    if (engine::call(0x42d158, {.eax = width, .edx = height, .ebx = at(kBuffers, s.slot)})) { s.set(2, 1); s.set(3, s.slot); }
    else { s.set(2, 0); put_back(kBuffers, s.slot); }
}
void copy_screen(Step& s) {               // good, slot
    if (first_free(kBuffers) == kNoSlot) return;
    s.slot = take(kBuffers);
    engine::call(kLockScreen);
    if (engine::call(0x42eb8c, {.eax = at(kBuffers, s.slot)})) { s.set(1, 1); s.set(2, s.slot); }
    else { s.set(1, 0); put_back(kBuffers, s.slot); }
    engine::call(kUnlockScreen);
}
void drop_buffer(Step& s) {
    s.slot = uint16_t(s.value(1));
    engine::call(0x42ea6c, {.eax = at(kBuffers, s.slot)});
    put_back(kBuffers, s.slot);
}
void draw_to_buffer(Step& s) {
    s.slot = uint16_t(s.value(1));
    engine::call(0x42ef30, {.eax = at(kBuffers, s.slot)});
}
void draw_buffer(Step& s) {               // enlarged
    const uint16_t x = uint16_t(s.value(1)), y = uint16_t(s.value(2)), w = uint16_t(s.value(3)), h = uint16_t(s.value(4));
    s.slot = uint16_t(s.value(5));
    const Buffer& b = buffer(s.slot);
    const addr where = at(kBuffers, s.slot);
    engine::call(kLockBuffer, {.eax = where});
    engine::call(kLockScreen);
    const uint32_t screen_pitch = ref<uint32_t>(0x447048);
    const addr screen = ref<addr>(0x44704c);
    engine::call(0x430054, {.eax = b.pixels, .edx = uint16_t(b.pitch / 2)}, {uint16_t(b.width), uint16_t(b.height), screen, uint16_t(screen_pitch / 2), x, y, w, h});
    engine::call(kUnlockScreen);
    engine::call(kUnlockBuffer, {.eax = where});
}
void hold_drawing(Step&) { ++ref<uint32_t>(0x447094); }       // as in the original, also where a script wants to let go
void draw_boss_bar(Step& s) { engine::draw_box(20, int16_t(view().height - 15), int16_t(3 * s.value(1)), 5, engine::color(31, 0, 0)); }

// A line that flickers like lightning, in short pieces that stray to both sides. Beside it runs a darker one.
void lightning(const Object& self, const int16_t* words) {
    const auto value = [&](int n) { return value_of(self, words[n]); };
    const int16_t x0 = int16_t(value(1)), y0 = int16_t(value(2)), x1 = int16_t(value(3)), y1 = int16_t(value(4));
    const uint16_t color = uint16_t(value(5));
    const double piece = int16_t(value(6));
    const int stray = int16_t(value(7));
    const int width = x1 - x0, height = y1 - y0;
    const double angle = x87::atan2_times(width, height, -1.0) + 1.570795;
    const double piece_x = x87::cosine_times(angle, piece), piece_y = x87::sine_times(angle, piece);
    const int pieces = int16_t(int(std::sqrt(double(width) * width + double(height) * height) / piece));
    const double aside_x = x87::cosine_times(angle + 1.570795, 1.0), aside_y = x87::sine_times(angle + 1.570795, 1.0);
    if (words[0] != 175) return;
    const auto whole = [](double v) { return int(int16_t(int(v))); };
    double x = 0, y = 0;                  // the end of the piece before
    for (int n = 1; n < pieces; ++n) {
        const double straight_x = n * piece_x, straight_y = n * piece_y;
        const int by = random() % (2 * stray) - stray;
        const double next_y = by * aside_y + straight_y, next_x = by * aside_x + straight_x;
        const double to_y = y0 + next_y, from_y = y0 + y, to_x = x0 + next_x, from_x = x0 + x;
        engine::draw_line(whole(from_x), whole(from_y), whole(to_x), whole(to_y), color);
        const uint16_t dark = uint16_t(color - engine::color(5, 5, 5));
        if (std::abs(int(next_x - x)) > std::abs(int(next_y - y))) {
            engine::draw_line(whole(from_x), whole(from_y + 1), whole(to_x), whole(to_y + 1), dark);
            engine::draw_line(whole(from_x), whole(from_y - 1), whole(to_x), whole(to_y - 1), dark);
        } else {
            engine::draw_line(whole(from_x + 1), whole(from_y), whole(to_x + 1), whole(to_y), dark);
            engine::draw_line(whole(from_x - 1), whole(from_y), whole(to_x - 1), whole(to_y), dark);
        }
        x = next_x; y = next_y;
    }
    const double from_x = x0 + x, from_y = y0 + y;
    engine::draw_line(whole(from_x), whole(from_y), x1, y1, color);
    if (std::abs(int(x1 - from_x)) > std::abs(int(y1 - (x0 + y)))) {          // as in the original: x0 where y0 is meant
        const uint16_t dark = uint16_t(color - engine::color(5, 5, 5));
        engine::draw_line(whole(from_x), whole(from_y + 1), x1, int16_t(y1 + 1), dark);
        engine::draw_line(whole(from_x), whole(from_y - 1), x1, int16_t(y1 - 1), dark);
    } else {
        const uint16_t dark = uint16_t(color - engine::color(2, 2, 2));
        engine::draw_line(whole(from_x + 1), whole(from_y), int16_t(x1 + 1), y1, dark);
        engine::draw_line(whole(from_x - 1), whole(from_y), int16_t(x1 - 1), y1, dark);
    }
}
void draw_lightning(Step& s) { lightning(s.self, s.words); }

// ---- sound -----------------------------------------------------------------------------------------------------------------------
using engine::Sound;
uint16_t& sound_in(uint16_t slot) { return ref<uint16_t>(at(kSounds, slot)); }
bool keep_sound(Step& s, addr load, const Text& t) {
    const engine::Shared<uint16_t> number;
    if (!engine::call(load, {.eax = t.at(), .edx = number.at()})) return false;
    s.slot = take(kSounds);
    sound_in(s.slot) = *number;
    return true;
}
void load_sound(Step& s) {                // good, slot, name. Without sound everything is good
    bool good = false;
    if (!engine::has_sound()) { s.set(2, 1); return; }
    {
        const Text t(s, s.value(4), 5);
        if (first_free(kSounds) != kNoSlot && (good = keep_sound(s, 0x42668c, t))) s.set(3, s.slot);
    }
    s.set(2, good);
}
void load_voice(Step& s) {
    bool good = false;
    if (!engine::has_sound()) { s.set(2, 1); return; }
    if (first_free(kSounds) != kNoSlot) {
        const Text t(s, s.value(4), 5);
        if ((good = keep_sound(s, 0x4267b0, t))) s.set(3, s.slot);
    }
    s.set(2, good);
}
void drop_sound(Step& s) {
    if (!engine::has_sound()) return;
    s.slot = uint16_t(s.value(1));
    engine::call(0x4268d4, {.eax = sound_in(s.slot)});
    put_back(kSounds, s.slot);
}
void play_sound(Step& s) {
    if (!engine::has_sound()) return;
    s.slot = uint16_t(s.value(1));
    Sound(sound_in(s.slot)).play();
}
void repeat_sound(Step& s) {
    if (!engine::has_sound()) return;
    s.slot = uint16_t(s.value(1));
    const int times = s.value(2);
    Sound(sound_in(s.slot)).repeat(times);
}
void place_sound(Step& s) {
    if (!engine::has_sound()) return;
    s.slot = uint16_t(s.value(1));
    const int x = s.value(2), y = s.value(3), z = s.value(4);
    Sound(sound_in(s.slot)).set_volume(volume_at(x, y - z));
}
void set_volume(Step& s) {
    if (!engine::has_sound()) return;
    s.slot = uint16_t(s.value(1));
    const int v = s.value(2);
    Sound(sound_in(s.slot)).set_volume(std::min(v, 100));
}
void get_volume(Step& s) {
    if (!engine::has_sound()) { s.set(1, 0); return; }
    s.slot = uint16_t(s.value(2));
    const Sound sound(sound_in(s.slot));
    s.set(1, sound.volume());
}
void is_closer(Step& s) {                 // than where the sound plays from now
    if (!engine::has_sound()) { s.set(1, 127); return; }
    s.slot = uint16_t(s.value(2));
    const int x = s.value(3), y = s.value(4), z = s.value(5);
    const Sound sound(sound_in(s.slot));
    s.set(1, sound.status() == Sound::Stopped || sound.volume() < volume_at(x, y - z));
}
void stop_sound(Step& s) {
    if (!engine::has_sound()) return;
    s.slot = uint16_t(s.value(1));
    Sound(sound_in(s.slot)).stop();
}
void get_status(Step& s) {
    if (!engine::has_sound()) { s.set(1, Sound::Stopped); return; }
    s.slot = uint16_t(s.value(2));
    const Sound sound(sound_in(s.slot));
    s.set(1, sound.status());
}
constexpr addr kPauseSounds = 0x427474, kResumeSounds = 0x4274cc, kPauseTrack = 0x417c04, kResumeTrack = 0x417c60;
void play_track(Step& s) {
    s.slot = uint16_t(s.value(1));
    engine::call(0x417ea0, {.eax = s.slot});
}
void get_track(Step& s) {
    s.set(1, ref<int16_t>(0x4ee210));
    engine::call(0x417ea0, {.eax = s.slot});  // as in the original, which then plays the track with the number of the last slot; no script asks
}

// ---- films, dialogs, the end of the level ----------------------------------------------------------------------------------------------
void show_film(addr name) {
    engine::call(kPauseTrack); engine::call(kPauseSounds);
    engine::call(0x427bc4, {.eax = name});
    engine::call(kResumeSounds); engine::call(kResumeTrack);
}
void play_film(Step& s) { show_film(s.text(s.word(1))); }
void play_rated_film(Step& s) { const bool bloody = ref<uint32_t>(0x45a368); show_film(s.text(s.word(bloody ? 1 : 2))); }
void keep_next_level(addr name) {
    const uint32_t bytes = uint32_t(std::strlen(ptr<const char>(name))) + 1;
    addr& next = ref<addr>(0x5123f0);
    next = engine::take_memory(bytes);
    std::memcpy(ptr(next), ptr(name), bytes);
}
void next_level(Step& s) { if (const Text t(s, s.word(2), 3); t) keep_next_level(t.at()); }
void end_game(Step&) { ref<uint32_t>(0x512464) = 1; engine::call(kPauseSounds); }
template <addr Function> void dialog(Step& s) {
    s.slot = uint16_t(s.value(2));
    s.set(1, int(engine::call(Function, {.eax = at(kBuffers, s.slot)})));
}
void read_pointer(Step& s) {
    engine::call(0x40c820);
    s.set(1, ref<int32_t>(0x46938c)); s.set(2, ref<int32_t>(0x469388)); s.set(3, ref<uint16_t>(0x4693c2) & 1);
}
template <int By> void hide_pointer(Step&) { ref<int32_t>(0x446800) += By; }

constexpr Entry kEntries[] = {
    {78, just<kLockScreen>}, {79, just<kUnlockScreen>}, {80, load_picture}, {81, drop_picture}, {82, draw_picture},
    {83, get_font_height}, {84, get_width}, {85, get_width_in_font}, {86, draw_title}, {87, draw_title_in_box}, {88, draw_in_font<false>}, {89, draw_in_font<true>},
    {90, draw_line}, {91, draw_box}, {92, just<0x42e77c>}, {93, just<0x42ef1c>}, {94, create_buffer}, {95, copy_screen}, {96, drop_buffer}, {97, draw_to_buffer},
    {98, draw_buffer}, {99, hold_drawing}, {100, hold_drawing}, {101, draw_boss_bar},
    {102, load_sound}, {103, load_voice}, {104, drop_sound}, {105, play_sound}, {106, repeat_sound}, {107, place_sound}, {108, set_volume}, {109, get_volume},
    {110, is_closer}, {111, stop_sound}, {112, get_status}, {113, just<kPauseSounds>}, {114, just<kResumeSounds>}, {115, play_track}, {116, get_track},
    {158, next_level}, {166, play_film}, {167, play_rated_film}, {168, dialog<0x4297d8>}, {169, dialog<0x42985c>}, {170, just<0x4298b8>}, {171, end_game},
    {175, draw_lightning}, {176, just<0x40add4>}, {189, just<0x426530>},
    {190, just<0x40c694>}, {191, read_pointer}, {192, just<0x40c754>}, {193, just<0x40c6ec>}, {194, hide_pointer<1>}, {195, hide_pointer<-1>},
};

void on_lightning(guest::Call& c) { lightning(ref<Object>(c.r.eax), ptr<const int16_t>(c.r.edx)); }
void on_next_level(guest::Call& c) { keep_next_level(c.r.eax); }
constexpr Function kFunctions[] = {
    {.where = 0x41ce20, .name = "draw lightning", .run = on_lightning, .prologue = 5, .result = 0, .prove = rehearsal::proof<0x41ce20, on_lightning, 0>},
    {.where = 0x42b71c, .name = "keep the next level", .run = on_next_level, .prologue = 5, .result = 0, .prove = rehearsal::proof<0x42b71c, on_next_level, 0>},
};
} // namespace
std::span<const Entry> media_operations() { return kEntries; }
std::span<const Function> media_functions() { return kFunctions; }
} // namespace ijh::port::script
