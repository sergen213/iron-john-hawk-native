#pragma once
#include <filesystem>
#include <string>
#include "core/config.h"
#include "core/paths.h"
#include "host/host.h"

namespace ijh::app {
struct SessionOptions {
    Settings settings;
    Paths paths;
    std::filesystem::path save_dir;
    int view_width = 640;                           // game pixels, see game::view_width
    bool check_scene = false;                       // compare the captured scene with every picture of the game
    int load_slot = -1;                             // start in this saved game; -1: main menu
    std::string arguments;                          // for the original program: a level file, /R FILE or /W FILE
};
// Loads the user's executable with its libraries and starts it. One session per process.
bool start_game(const SessionOptions&, host::Application&, std::string& error);
} // namespace ijh::app
