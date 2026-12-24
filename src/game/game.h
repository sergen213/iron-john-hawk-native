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

// timing.cpp
void install_timing(const Settings&);
struct Rates { double ticks = 0, frames = 0; };            // clock ticks and pictures per second, over the last second
Rates rates();                                             // any thread
} // namespace ijh::game
