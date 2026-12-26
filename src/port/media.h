#pragma once
// Sound, music, films and keys: the data as the program keeps it, and what the parts of this subsystem offer each other and the rest of the
// game. Addresses in brackets are those of the original function.
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>
#include "port/data.h"
#include "port/media_platform.h"
#include "port/port.h"

namespace ijh::port::medium {
#pragma pack(push, 1)
struct Sound {                            // in memory; 0x13 bytes
    uint32_t loaded;
    addr data;
    int16_t channel;                      // that plays it; -1: none
    uint8_t volume;                       // 0 to 127
    uint32_t is_speech;                   // samples without a header
    uint32_t bytes;                       // of speech
};
struct SoundEntry {                       // of the list of sounds, which are loaded only once
    guest::Ptr<SoundEntry> next;
    addr name;
    uint32_t users;
    guest::Ptr<Sound> sound;
};
struct Channel { platform::Voice voice; guest::Ptr<Sound> sound; };
struct Listener {                         // gets the keys that are pressed, for typing
    guest::Ptr<Listener> next, previous;
    uint32_t room, count, first;
    struct { char character; uint8_t code; } keys[1]; // a ring of `room`
};
struct Listeners { guest::Ptr<Listener> first, last; }; // a ring too: the last one leads back here
struct Store {                            // a file that is kept in memory, for scripts; 0x25 bytes
    static constexpr uint32_t kBlock = 0x200;
    struct Block { guest::Ptr<Block> next; uint32_t end; }; // and its bytes; end: position of the byte after them
    guest::Ptr<Store> next;
    addr name;
    Block start;                          // before the first real block
    uint32_t is_open;
    uint8_t mode;
    guest::Ptr<Block> before;             // the block in front of the one that is in use
    uint32_t offset;                      // in that one
    uint32_t bytes;
    guest::Ptr<Block> before_next;
};
struct FilmPicture { uint32_t type, w, h; int32_t origin_x, origin_y; uint32_t flags, unused[2], bytes; addr pixels, palette; }; // see Surface in resources.h
#pragma pack(pop)
static_assert(sizeof(Sound) == 0x13 && sizeof(SoundEntry) == 16 && offsetof(Listener, keys) == 0x14);
static_assert(sizeof(Store) == 0x25 && offsetof(Store, before) == 0x15 && offsetof(Store, before_next) == 0x21);

// ---- sounds: media_sound.cpp ----------------------------------------------------------------------------------------------
constexpr int kChannels = 16;
inline bool has_sound() { return ref<uint32_t>(0x446ef8); }
inline Channel& channel(int n) { return ref<Channel>(0x50e820 + addr(n) * addr(sizeof(Channel))); }
inline int effects_volume() { return ref<int32_t>(0x45a03c); }  // the player's setting, 0 to 10
void start_sound();                       // [0x4269c0]
void end_sound();                         // [0x426b9c]
void report_sound();                      // to the log [0x426ad0]
bool start_sound_list(uint32_t room);     // [0x4265f0]
void end_sound_list();                    // [0x426678]
bool add_sound(addr name, uint16_t& number); // [0x42668c]
bool add_speech(addr name, uint16_t& number); // [0x4267b0]
void drop_sound(uint16_t number);         // [0x4268d4]
Sound* sound(uint16_t number);            // [0x426970]
bool read_sound(addr name, Sound&);       // [0x426c3c]
void release_sound(Sound&);               // [0x426dbc]
void play(Sound&);                        // [0x426dfc]
void repeat(Sound&, int times);           // [0x4271c8]
void stop(Sound&);                        // [0x42737c]
int repeats_left(const Sound&);           // [0x427350]
platform::Playing state(const Sound&);    // [0x4273c8]
void set_volume(Sound&, uint8_t);         // [0x4273f8]
uint8_t volume(const Sound&);             // [0x427464]
void set_effects_volume(int);             // 0 to 10 [0x426bbc]
void pause_sounds();                      // [0x427474]
void resume_sounds();                     // [0x4274cc]

// ---- music: media_music.cpp -----------------------------------------------------------------------------------------------
bool start_music();                       // [0x417ad0]
void end_music();                         // [0x417b74]
void choose_track(int);                   // to be played by keep_music_playing; 0: none [0x417ea0]
void keep_music_playing(int volume);      // 0 to 10 [0x417c88]
bool stop_music();                        // [0x417bc0]
bool pause_music();                       // [0x417c04]
bool resume_music();                      // [0x417c60]
void report_music();                      // to the log [0x417f28]

// ---- films: media_film.cpp ------------------------------------------------------------------------------------------------
void play_film(const char* name);         // until it ends or a key is pressed [0x427bc4]

// ---- keys: media_keyboard.cpp ---------------------------------------------------------------------------------------------
void start_keyboard();                    // [0x40ac7c]
void end_keyboard();                      // [0x40ad50]
bool read_keyboard();                     // once per step; false: a recording has ended [0x40add4]
void begin_recording(addr file);          // [0x40b2d8]
void end_recording();                     // [0x40b43c]
void begin_replay(addr file);             // [0x40b4c0]
void end_replay();                        // [0x40b668]
Listener* add_listener(uint32_t room);    // [0x40b698]
void remove_listener(Listener*);          // [0x40b6e4]
bool has_typed(const Listener&);          // [0x40b70c]
bool take_typed(Listener&, char* character, uint8_t* code); // [0x40b71c]

// ---- the rest: media_start.cpp, media_stores.cpp --------------------------------------------------------------------------
void start_clock();                       // [0x4276cc]
void end_clock();                         // [0x427738]
void start_stores();                      // [0x418f50]
Store* open_store(const char* name, uint8_t mode); // 1: writes a new one [0x418f88]
void close_store(Store&);                 // [0x41909c]
uint32_t write_store(Store&, const uint8_t* from, uint32_t size, uint32_t count); // [0x4190a4]
uint32_t read_store(Store&, uint8_t* to, uint32_t size, uint32_t count); // [0x419198]
void delete_store(const char* name);      // [0x41926c]

std::span<const Function> sound_functions(), music_functions(), film_functions(), keyboard_functions(), start_functions(), store_functions();
} // namespace ijh::port::medium
