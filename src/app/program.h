#pragma once
// Where the two programs differ. ijh-native (program_own.cpp) is the game in our own source and reads only the user's data files. ijh-reference
// (src/reference/program.cpp) maps the user's IJWIN.EXE as well and runs it, to compare our functions with it; it is built with IJH_BUILD_REFERENCE.
#include <filesystem>
#include <string>

namespace ijh::app {
bool can_play(const std::filesystem::path& game_dir, std::string& why_not);   // whether the installation has what this program needs
bool prepare_program(const std::filesystem::path& game_dir, std::string& error);              // after host::install, before anything is hooked
bool run_program(std::string& error);                          // on a thread of its own; returns at once
bool report_comparison();                                     // after the end, to the standard output; false: something differed. Nothing to say in ijh-native
} // namespace ijh::app
