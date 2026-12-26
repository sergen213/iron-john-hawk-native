#include "app/program.h"
#include "core/paths.h"
#include "port/port.h"
#include "runtime/guest.h"

namespace ijh::app {
bool can_play(const std::filesystem::path& game_dir, std::string& why_not) {
    // What the main menu needs. Levels, films and music may be incomplete; the launcher tells about those.
    for (const char* const file : {"MISC.GOB", "SCRIPT.GOB", "OBJECTS.GOB", "PROG.FNT", "COMICW.YAF", "COMICB.YAF"})
        if (!resolve_nocase(game_dir, file)) { why_not = std::string("The game's file ") + file + " is missing in\n" + game_dir.string(); return false; }
    return true;
}
bool prepare_program(const std::filesystem::path&, std::string& error) {
    if (!port::install_own()) { error = "There is no memory for the game's data."; return false; }
    return true;
}
bool run_program(std::string& error) {
    constexpr guest::addr kRun = 0x403ef0;
    return guest::start_function(kRun, error);
}
bool report_comparison() { return true; }
} // namespace ijh::app
