#pragma once
// What is special to this program: its settings file, and changes to its code after it is mapped and before it starts.
// Addresses are those of the disc's IJWIN.EXE (docs/executable-versions.md); guest::patch and the hooks check the code first.
#include <filesystem>
#include <string>
#include "core/config.h"

namespace ijh::game {
// config_file.cpp: IronJohn.INI in the save folder; keeps what the game itself wrote there.
void write_configuration(const std::filesystem::path& save_dir, const Settings&);

// messages.cpp: the program's log and error texts go to ours.
void install_messages();
std::string fatal_message();                               // why the game ended itself; empty otherwise

// view.cpp: widens the picture; its height is always 400
int view_width(Aspect, int window_w, int window_h);        // in game pixels, 640 to 1424
void install_view(int width);
inline void (*g_widen_original)(int width, uint32_t game_width) = nullptr;     // the reference build's, for the code of the original
std::string level_file(int id);                              // 101 to 803, see docs/level-compatibility.md; empty: no such level

// timing.cpp
void install_timing(const Settings&);
void log_states(const std::filesystem::path&);              // one line per step, for comparing two runs; before the start
uint64_t level_steps();                                     // steps of the level loop so far, 14.4 a second; stands still elsewhere
void place_hero(double x, double y, double z, int direction); // for tests of the exits of a level
struct Rates { double ticks = 0, frames = 0; };            // clock ticks and pictures per second, over the last second
Rates rates();                                             // any thread
} // namespace ijh::game
