#pragma once
// Boundary between the guest's Windows API (guest threads) and the application (main thread).
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ijh::win32 {
struct Frame { const uint8_t* pixels; int width, height, pitch /* bytes */, bpp /* always 16: RGB565 */; };

// Implemented by the application. Called on guest threads; implementations copy what they keep and return quickly.
class Host {
public:
    virtual ~Host() = default;
    virtual void present(const Frame&) = 0;                   // the primary surface changed
    virtual int message_box(std::string_view text, std::string_view caption, uint32_t flags) = 0; // blocks; UTF-8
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

void install(const Options&, Host&);   // registers every export; call before loading the executable
void shutdown();                       // stops audio
void set_volumes(int master, int music, int effects, int voice);
void set_audio_paused(bool);
// The game's clock is a 72 Hz Miles timer. While held, game time stands still.
void hold_clock(bool);
uint64_t clock_ticks();
int64_t tick_time();                   // CLOCK_MONOTONIC nanoseconds of the last tick
// The voices as they are, and back to that. For comparisons that play sounds twice.
std::shared_ptr<const void> voices();
void set_voices(const std::shared_ptr<const void>&);
void wait_tick();                      // sleeps until the next one; guest threads
bool film_playing();
Frame back_buffer();                   // where the next picture is being drawn; guest thread only, null pixels before the first mode

// Input from the application. Safe from any thread. The game reads DirectInput only, so this is all it ever sees.
void feed_key(uint32_t dik, bool down);                      // DirectInput scan code, 0x80 and up for extended keys
void feed_mouse_motion(int dx, int dy);                      // game pixels
void feed_mouse_button(int button, bool down);               // 0 left, 1 right, 2 middle
void release_all_input();                                    // the window lost the focus
struct Motion { int x = 0, y = 0; };
Motion waiting_motion();                                     // of the mouse: fed, but not yet read by the game
// The keyboard for the game's own rewritten code (src/port), which needs no DirectInput.
struct KeyChange { uint8_t dik; bool down; };
void keep_keys(bool on);                                     // from now on; forgets what was kept
std::vector<KeyChange> take_keys();                          // since the last time
std::array<uint8_t, 256> held_keys();                        // 0x80: down

void post_focus(bool focused);
void post_close();
bool window_ready();

// Text conversion between the game's code page 1252 and UTF-8.
std::string to_utf8(std::string_view cp1252);
std::string to_cp1252(std::string_view utf8);                // unmappable characters are dropped

// Guest path ("SAVE\\00000\\SAVE.SAV", "C:\\IronJohn\\...") to a host path; empty when outside the game drive.
std::filesystem::path host_path(std::string_view guest_path, bool for_write);
} // namespace ijh::win32
