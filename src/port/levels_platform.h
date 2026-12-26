#pragma once
// What levels need from the rest of the program and from the system. levels_platform.cpp has today's way to get it.
#include <cstdint>
#include <string>
#include <vector>
#include "port/levels.h"

namespace ijh::port::level::outside {
// ---- parts of the program that belong to others -----------------------------------------------------------------------
void pause_sounds();
void end_sounds();                                   // all are given back
void stop_track();
void play_track(int32_t number);                     // -1: none
void keep_track_playing();                           // from its beginning again when it is over, with the volume of the settings
bool load_sound(char* name, uint16_t& number);
void drop_sound(uint16_t number);
const char* sound_name(uint16_t number);
uint16_t repetitions(uint16_t sound);                // that are left of a sound in a loop; kNoNumber if it does not play in one
void repeat_silently(uint16_t sound, uint16_t times);
void play_film(addr name);

void begin_loading_picture();
void show_loading();                                 // a step of its bar
void wait_after_loading();                           // until the player wants to go on

bool make_buffer(uint32_t width, uint32_t height, addr buffer);         // that can be drawn to
void drop_buffer(addr buffer);
void draw_to(addr buffer);
void draw_to_screen();
void lock_screen_for_level();
void lock_screen();
void unlock_screen();
void lock(addr buffer);
void unlock(addr buffer);
void show_picture();
void small_picture_of(addr buffer, Surface&);        // on the heap; the buffer is locked

struct Keys { bool space, enter; };
Keys keys();

// ---- parts of a level that src/game hooks, or that are compared by themselves -----------------------------------------------
void follow_view();                                  // the camera, for the picture of this step
void draw_map();
void draw_objects();
void paint();
void empty_picture();
void draw_display();                                 // by the scripts
void step_objects_and_scripts();
void save(int slot, addr name, addr picture);
void load(int slot);
void enter(addr name);
void leave();
void read(LevelText&, bool state_follows);
void read_state_from(File&);
void write_state_to(File&);

// The player chooses a slot in a dialog. False: neither.
bool ask_where_to_save(Surface& picture, addr slot, addr name);
bool ask_what_to_load(Surface& picture, addr slot);
void ask_for_options();

// ---- time ---------------------------------------------------------------------------------------------------------------------
uint32_t ticks();                                    // 72 a second

// ---- the system's folders ---------------------------------------------------------------------------------------------------------
struct Entry { std::string name; bool is_folder; };
std::vector<Entry> list(const std::string& pattern); // in the order of their names
} // namespace ijh::port::level::outside
