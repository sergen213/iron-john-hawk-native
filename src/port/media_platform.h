#pragma once
// What the game asks of the machine for sound, music, films, keys and time. The game's logic is in the other media files; this border is all that has to be
// written again when the emulated Miles, Smacker and DirectInput go. Today's implementation: media_platform.cpp.
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>
#include "runtime/guest.h"

namespace ijh::port::platform {
using guest::addr;

// ---- sounds ---------------------------------------------------------------------------------------------------------------
using Device = uint32_t;
bool open_sound(Device&);
void close_sound();
std::string sound_error();                // of the last thing that failed
void set_master_volume(Device, int);      // 0 to 127, like all volumes here

using Voice = uint32_t;                   // plays one sound; 0: none
enum class Playing : uint32_t { Free = 1, Done = 2, Yes = 4, Paused = 8 };
Voice new_voice(Device);                  // 0: failed
void free_voice(Voice);
bool set_wave(Voice, addr file);          // a WAV file in memory, which stays there while it is played
void set_samples(Voice, addr data, uint32_t bytes, int rate); // 8 bits, mono
void set_volume(Voice, int);
void set_repeats(Voice, int times);       // 0: for ever
int repeats_left(Voice);
void start(Voice);
void pause(Voice);
void resume(Voice);
void stop(Voice);
Playing state(Voice);

addr read_wave(addr path);                // 0: failed. For sounds memory of its own is used, because they may still be heard when it is given back
addr take_wave_memory(uint32_t bytes);
void give_back_wave_memory(addr);
uint32_t file_bytes(addr path);

// ---- music ----------------------------------------------------------------------------------------------------------------
using Disc = uint32_t;                    // 0: none
enum class Music : uint32_t { Failed, Playing, Paused, Stopped };
Disc open_music();
void close_music(Disc);
Music music_state(Disc);
int music_tracks(Disc);
void play_track(Disc, int track);         // once
void stop_music(Disc);
void set_music_volume(Disc, int);

// ---- films ----------------------------------------------------------------------------------------------------------------
using Film = addr;                        // 0: none
struct FilmSize { uint32_t width, height, pictures; };
Film open_film(addr path, bool with_sound); // its sound begins with the first picture
void close_film(Film);
FilmSize film_size(Film);
void set_film_volume(Film, int);          // 0x8000: as it is
void set_film_target(Film, addr pixels, uint32_t left, uint32_t pitch, uint32_t lines);
bool draw_film(Film);                     // the present picture into the target; false: failed
void next_picture(Film);
bool film_waits(Film);                    // the present picture is not due yet. May sleep a little, so ask in a loop
bool has_new_palette(Film);
std::span<const uint8_t, 768> film_palette(Film); // red, green, blue

// ---- keys ----------------------------------------------------------------------------------------------------------------
struct Key { uint8_t code; bool down; };  // codes of DirectInput: 0x80 and up are the extended keys
void open_keyboard();                     // from now on keys are kept for take_keys
void close_keyboard();
std::vector<Key> take_keys();             // since the last time, in their order
std::array<uint8_t, 256> held_keys();     // 0x80: down
enum class Lock : uint32_t { Caps = 0x14, Num = 0x90 };
bool is_locked(Lock);

// ---- time, windows, settings -----------------------------------------------------------------------------------------------
void start_clock(int per_second, void (*tick)()); // which runs on a thread of its own
void stop_clock();
void handle_window_message();             // one, if there is any
uint32_t claim_single_run(const char* name); // 0: the program is running already
void end_single_run(uint32_t claim);
int read_setting(addr section, addr key, int fallback, addr file);
void write_setting(addr section, addr key, const char* value, addr file);
} // namespace ijh::port::platform
