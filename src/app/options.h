#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include "core/config.h"
#include "core/paths.h"

namespace ijh::app {
struct CommandLine {
    bool help = false, version = false, launcher = false, self_test = false, benchmark = false, safe_mode = false, headless = false, diagnostics = false;
    std::filesystem::path self_test_json, export_diagnostics, script, output_dir;
    int benchmark_seconds = 20;
    bool check_scene = false;
    std::string game_arguments;              // passed to the original program
    int load_slot = -1;                      // start in this saved game; -1: main menu
    std::filesystem::path state_log;
    std::filesystem::path record, replay;    // the original program's /W and /R
    std::vector<std::string> inspect;        // for ijh-resources
    std::vector<std::string> arguments;      // everything, for the commands of the importer and the enhancement cache
    std::string error;
};
// Settings come from the configuration file first; command-line options override them for this run only.
CommandLine parse(int argc, char** argv, Paths&, Settings&);
extern const char* const kHelp;
} // namespace ijh::app
