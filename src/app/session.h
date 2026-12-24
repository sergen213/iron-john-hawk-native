#pragma once
#include <filesystem>
#include <string>
#include "core/config.h"
#include "core/paths.h"
#include "win32/host.h"

namespace ijh::app {
struct SessionOptions {
    Settings settings;
    Paths paths;
    std::filesystem::path save_dir;
    std::string arguments;                          // for the original program: a level file, /R FILE or /W FILE
};
// Loads the user's executable with its libraries and starts it. One session per process.
bool start_game(const SessionOptions&, win32::Host&, std::string& error);
} // namespace ijh::app
