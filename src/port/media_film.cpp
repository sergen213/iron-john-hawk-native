// Films: pictures of 8 bits a pixel in the middle of a black screen. Space, Escape and Enter end them.
#include "core/log.h"
#include "port/media.h"
#include "port/media_calls.h"
#include "port/media_keyboard.h"
#include "port/media_trial.h"
#include "port/resources_files.h"
#include <algorithm>
#include <cstring>
#include <optional>

namespace ijh::port::medium {
using namespace guest;
namespace {
constexpr addr kReadKeyboard = 0x40add4;                      // by address, so that a comparison sees one step and not its parts
struct Palette { uint16_t colors[256]; };                     // in the screen's format

void set_palette(platform::Film film, Palette& to) {
    const PixelFormat f = screen_format();
    const auto from = platform::film_palette(film);
    for (size_t n = 0; n < std::size(to.colors); ++n) to.colors[n] = uint16_t(from[n * 3] >> 3 << f.red | from[n * 3 + 1] >> 3 << f.green | from[n * 3 + 2] >> 3 << f.blue);
}
// Where the film is: in the working folder, in the game's folder, or on the disc.
std::optional<std::string> find_film(const std::string& name) {
    constexpr addr kGameFolder = 0x45a044, kDiscFolder = 0x45a36c;
    const auto in_folder = [](std::string folder) { return folder.ends_with('\\') ? folder : folder + '\\'; };
    for (const std::string& path : {name, in_folder(ptr<const char>(kGameFolder)) + name, in_folder(ptr<const char>(kDiscFolder)) + "VIDEOS\\" + name})
        if (files::exists(path.c_str())) return path;
    return std::nullopt;
}
// The picture that is being drawn can be reached only between these two.
void begin_drawing() { call(0x42d17c); }
void end_drawing() { call(0x42ee94); }
void clear_screen() {
    constexpr uint32_t kBlack = 0;
    begin_drawing();
    call(0x42fea0, {.eax = 0, .ecx = uint32_t(int16_t(view().height)), .edx = 0, .ebx = uint32_t(int16_t(view().width))}, {kBlack});
    end_drawing();
}

class Player {
public:
    explicit Player(platform::Film film) : film_(film), size_(platform::film_size(film)) {
        // The film writes into a picture of the kind that the game has for sprites: each row begins with its form.
        constexpr uint32_t kRowHead = 3, kPicturesOf8Bits = 4, kOwnsPixels = 1;
        struct [[gnu::packed]] RowHead { uint8_t kind; uint16_t length; };
        constexpr uint8_t kLongRunOfPixels = 3;
        const uint32_t pitch = size_.width + kRowHead;
        *picture_ = {kPicturesOf8Bits, size_.width, size_.height, 0, 0, kOwnsPixels, {}, size_.height * pitch, 0, 0};
        picture_->pixels = take_memory(picture_->bytes);
        for (uint32_t y = 0; y < size_.height; ++y) ref<RowHead>(picture_->pixels + y * pitch) = {kLongRunOfPixels, uint16_t(size_.width)};
        clear_screen();
        platform::set_film_target(film_, picture_->pixels, kRowHead, pitch, size_.height);
        set_palette(film_, *palette_);
    }
    void play() {
        show();
        if (size_.pictures <= 1) return;
        clear_screen();                                       // of the second buffer
        platform::next_picture(film_);
        // A key ends the film only if it was not already down when the film began.
        constexpr int kKeys = 3;
        constexpr uint8_t kCodes[kKeys] = {0x39, 0x01, 0x1c};   // Space, Escape, Enter
        bool was_up[kKeys] = {};
        for (uint32_t shown = 1;;) {
            while (platform::film_waits(film_)) {}
            call(kReadKeyboard);
            for (int k = 0; k < kKeys; ++k) if (!key_states()[kCodes[k]]) was_up[k] = true;
            for (int k = 0; k < kKeys; ++k)
                if (key_states()[kCodes[k]] && was_up[k]) {
                    while (key_states()[kCodes[k]]) call(kReadKeyboard);
                    return;
                }
            if (platform::has_new_palette(film_)) set_palette(film_, *palette_);
            show();
            if (++shown >= size_.pictures) return;
            platform::next_picture(film_);
        }
    }
    void end() {
        give_back(picture_->pixels);
        platform::close_film(film_);
    }
private:
    void show() {
        begin_drawing();
        if (platform::draw_film(film_)) {
            const auto middle = [](int room, uint32_t size) { return (uint32_t(room) - size) >> 1; };
            call(0x40120c, {.eax = middle(view().width, size_.width), .ecx = 0, .edx = palette_.at(), .ebx = middle(view().height, size_.height), .esi = picture_.at()});
            call(0x42e77c);
        }
        end_drawing();
    }
    platform::Film film_;
    platform::FilmSize size_;
    engine::Shared<FilmPicture> picture_;
    engine::Shared<Palette> palette_;
};
} // namespace

void play_film(const char* name) {
    if (!has_sound()) { log::debug(log::Cat::Video, "films need sound: {}", name); return; }
    const auto path = find_film(name);
    if (!path) return;
    const engine::Scratch text(uint32_t(path->size()) + 1);
    std::strcpy(ptr<char>(text.at()), path->c_str());
    const platform::Film film = platform::open_film(text.at(), true);
    if (!film) return;
    pause_sounds();
    platform::set_film_volume(film, effects_volume() * 0x8000 / 10);
    Player player(film);
    player.play();
    player.end();
    resume_sounds();
}

// ---- the list of functions, with invented situations --------------------------------------------------------------------------
namespace {
using Random = std::mt19937;
uint32_t& films_started() { return ref<uint32_t>(0x446f08); }
void situation(Random& r, Call& c) {
    static const char* const kNames[] = {"INTRO.SMK", "VIDEOS\\INTRO.SMK", "D:\\VIDEOS\\END1.SMK", "NONE.SMK", "FALL.SMK"};
    const char* const name = kNames[r() % 5];
    c.r.eax = trial::memory(uint32_t(std::strlen(name)) + 1);
    std::strcpy(ptr<char>(c.r.eax), name);
    ref<uint32_t>(0x446ef8) = r() % 10 != 0;
    ref<int32_t>(0x45a03c) = int(r() % 11);
    ref<int32_t>(0x447050) = r() % 3 ? 640 : 1000; ref<int32_t>(0x447054) = r() % 3 ? 400 : 480;
    for (int n = 0; n < kChannels; ++n) channel(n) = {r() % 2 ? 0x100u + uint32_t(n) : 0, {}};
    const int green_bits = r() % 2 ? 6 : 5;
    ref<int32_t>(0x512ab0) = 5 + green_bits; ref<int32_t>(0x512aa8) = 5; ref<int32_t>(0x512aac) = 0;
    films_started() = r() % 2;
}
constexpr auto kProve = &trial::prove;
constexpr Function kFunctions[] = {
    // The library gets the sound device from the program. Ours has it anyway.
    {.where = 0x4278a8, .name = "start the films", .run = [](Call&) { films_started() = 1; }, .prologue = 8, .result = 0, .vary_call = situation, .variations = 10, .prove = kProve},
    {.where = 0x4278e4, .name = "end the films", .run = [](Call&) { films_started() = 0; }, .prologue = 9, .result = 0, .vary_call = situation, .variations = 10, .prove = kProve},
    {.where = 0x42791c, .name = "palette of a film", .run = [](Call& c) { set_palette(c.r.eax, ref<Palette>(c.r.edx)); }, .prologue = 6, .result = 0,
     .outputs = [](const Call& c, std::vector<Function::Output>& out) { out.push_back({c.r.edx, sizeof(Palette)}); },
     .vary_call = [](Random& r, Call& c) {
         situation(r, c);
         c.r.eax = trial::memory(0x380); c.r.edx = trial::memory(sizeof(Palette));
         for (uint32_t k = 0; k < 768; ++k) ref<uint8_t>(c.r.eax + 0x6c + k) = uint8_t(r());
     }, .variations = 100, .prove = kProve},
    // Goes with them: 0x427524 0x427888 0x4279e4
    {.where = 0x427bc4, .name = "play a film", .run = [](Call& c) { play_film(ptr<const char>(c.r.eax)); }, .prologue = 5, .result = 0, .vary_call = situation, .variations = 300, .prove = kProve},
};
} // namespace
std::span<const Function> film_functions() { return kFunctions; }
} // namespace ijh::port::medium
