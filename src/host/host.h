#pragma once
// The machine as the game's code sees it: picture, sound, films, clock, keys, mouse, files and settings. The application is on the other side and runs on the
// main thread; everything else here may be called from any thread.
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ijh::audio { class Mixer; }
namespace ijh::host {
struct Frame { const uint8_t* pixels; int width, height, pitch /* bytes */, bpp /* always 16: RGB565 */; };

// Implemented by the application. Called on the game's threads; implementations copy what they keep and return quickly.
class Application {
public:
    virtual ~Application() = default;
    virtual void present(const Frame&) = 0;                   // the picture on the screen changed
    virtual int message_box(std::string_view text, std::string_view caption, uint32_t flags) = 0; // blocks; UTF-8; flags and answer as in Windows
};

struct Options {
    std::filesystem::path game_dir;    // read-only original data
    std::filesystem::path overlay_dir; // everything the game writes; shadows game_dir
    std::string arguments;             // command line after the program name
    int screen_width = 640, screen_height = 480; // of the desktop the program sees
    bool skip_intro = false;           // the first film is treated as missing, which the program allows for
    int master_volume = 100, music_volume = 100, effects_volume = 100, voice_volume = 100; // percent
    std::string audio_device;
};
void install(const Options&, Application&);                   // before the game starts
const Options& options();
Application& application();
void shutdown();                                              // stops the sound

// ---- picture (picture.cpp) ----------------------------------------------------------------------------------------------------------------------------
void present(const Frame&);
void wait_for_monitor();                                      // 70 pictures a second: the only clock of menus and of the credits
void set_back_buffer(const Frame&);                           // where the next picture is being drawn
Frame back_buffer();                                          // the game's thread only; null pixels before the first picture
void set_window_ready(bool);                                  // the game has its screen
bool window_ready();

// ---- clock (clock.cpp): 72 ticks a second, by which the game goes ---------------------------------------------------------------------------------------
void run_clock(const std::function<void()>& tick);            // on the calling thread, until stop_clock or the end of the game
void set_clock_rate(int ticks_per_second);
void start_clock();
void stop_clock();
std::recursive_mutex& clock_mutex();                          // held while a tick runs
void hold_clock(bool);                                        // while held, game time stands still
uint64_t clock_ticks();
int64_t tick_time();                                          // CLOCK_MONOTONIC nanoseconds of the last tick
void wait_tick();                                             // sleeps until the next one

// ---- keys and mouse (input.cpp) -------------------------------------------------------------------------------------------------------------------------
// From the application. Codes of keys are those of DirectInput, 0x80 and up for extended keys.
void feed_key(uint32_t code, bool down);
void feed_mouse_motion(int dx, int dy);                       // game pixels
void feed_mouse_button(int button, bool down);                // 0 left, 1 right, 2 middle
void release_all_input();                                     // the window lost the focus
struct Motion { int x = 0, y = 0; };
Motion waiting_motion();                                      // fed, but not yet read by the game
// To the game.
struct KeyChange { uint8_t code; bool down; };
void keep_keys(bool on);                                      // from now on; forgets what was kept
std::vector<KeyChange> take_keys();                           // since the last time
std::array<uint8_t, 256> held_keys();                         // 0x80: down
void set_key_listener(std::function<void(KeyChange)>);        // is told of each change as well
struct Mouse { int dx, dy; std::array<bool, 4> buttons; };
Mouse take_mouse();                                           // moved since the last time
void forget_motion();

void post_focus(bool focused);
void post_close();

// ---- sounds (sound.cpp) -----------------------------------------------------------------------------------------------------------------------------------
audio::Mixer& mixer();
bool open_sound(std::string& error);                          // without a device everything goes on in silence, with its timing
void set_volumes(int master, int music, int effects, int voice);
void set_audio_paused(bool);
void set_effects_level(int);                                  // 0 to 127, like all levels here
enum class Playing : uint32_t { Free = 1, Done = 2, Yes = 4, Paused = 8 };
using Voice = uint32_t;                                       // 0: none
Voice new_voice();
void free_voice(Voice);
void reset_voice(Voice);
bool set_wave(Voice, std::span<const uint8_t> file);          // a WAV file, which stays in memory while it is played
void set_samples(Voice, std::span<const uint8_t>);
void set_sample_format(Voice, int channels, int bits);
void set_sample_rate(Voice, int);
void set_volume(Voice, int);
void set_repeats(Voice, int times);                           // 0: for ever
int repeats_left(Voice);
void start(Voice);
void pause(Voice);
void resume(Voice);
void stop(Voice);
Playing state(Voice);
void stop_voices_in(const uint8_t* from, const uint8_t* to);  // before this memory is given back
// The voices as they are, and back to that. For comparisons that play sounds twice.
std::shared_ptr<const void> voices();
void set_voices(const std::shared_ptr<const void>&);

// ---- music from the disc (music.cpp) ------------------------------------------------------------------------------------------------------------------------
constexpr int kFirstTrack = 2, kLastTrack = 10;               // track 1 has the data
void open_music();
void play_track(int track, uint32_t from_ms, uint32_t ms);    // once
uint32_t track_length(int track);                             // in milliseconds; 0: missing
void stop_music();
bool music_plays();
void set_music_level(int);

// ---- films (film.cpp), one at a time ------------------------------------------------------------------------------------------------------------------------
struct FilmInfo { uint32_t width, height, pictures, picture_ms; };
std::optional<FilmInfo> open_film(std::string_view name);     // with its first picture and palette. Nothing if it is missing or to be skipped
void close_film();
bool film_playing();
void set_film_level(uint32_t);                                // 0x8000: as it is
std::span<const uint8_t> film_pixels();                       // numbers of colours, a row after the other
std::span<const uint8_t, 768> film_palette();                 // red, green, blue
bool film_palette_changed();
void begin_film();                                            // its first picture is shown: sound and timing start
uint32_t next_film_picture();                                 // returns its number
bool film_waits(uint32_t picture);                            // it is not due yet. May sleep a little, so ask in a loop

// ---- files, settings, texts (files.cpp, settings.cpp, text.cpp) ------------------------------------------------------------------------------------------------
// The game names its files as on Windows ("SAVE\\00000\\SAVE.SAV", "C:\\IronJohn\\...", "D:\\..."). They are looked for in the folder of the saves first and then in
// the installation; everything is written to the former. Empty when the name leads outside.
std::filesystem::path host_path(std::string_view name, bool for_write);
struct Entry { std::string name; bool is_folder; uint64_t bytes; std::filesystem::file_time_type time; };
std::vector<Entry> list_files(std::string_view pattern);      // * and ? in the last part; in the order of their names; the names in code page 1252
bool set_current_folder(std::string_view);                    // relative names begin there
std::string current_folder();                                 // relative to the game's own, "" at first
uint64_t free_space();                                        // for saved games

std::optional<std::string> read_setting(std::string_view file, std::string_view section, std::string_view key);
bool write_setting(std::string_view file, std::string_view section, std::string_view key, std::optional<std::string_view> value);        // nothing: removes it

std::string to_utf8(std::string_view cp1252);
std::string to_cp1252(std::string_view utf8);                 // unmappable characters are dropped
} // namespace ijh::host
