// The program that runs the original, for comparisons. IJH_PORT chooses what of it: "original" runs the original alone, "native" puts our functions in the place
// of its own, and "compare" runs both and compares what they do.
#include "app/program.h"
#include "core/paths.h"
#include "game/game.h"
#include "installer/installer.h"
#include "port/port.h"
#include "port/resources_journal.h"
#include "port/script_rehearsal.h"
#include "reference/program.h"
#include "reference/runtime/program.h"
#include "reference/win32/internal.h"
#include <cstdlib>
#include <format>
#include <iostream>
#include <optional>

namespace ijh::app {
namespace {
std::optional<guest::Module> g_original;
bool g_compares = false;
} // namespace
bool can_play(const std::filesystem::path& game_dir, std::string& why_not) {
    const auto version = installer::identify(game_dir);
    const bool original = version.program == installer::Program::Runnable; // never a changed one: it runs as it is
    if (!original) why_not = "The original IJWIN.EXE of the disc is needed for a comparison, and is not in\n" + game_dir.string();
    return original;
}
bool prepare_program(const std::filesystem::path& game_dir, std::string& error) {
    win32::install();
    const auto file = resolve_nocase(game_dir, "ijwin.exe");
    if (!file) { error = "ijwin.exe was not found in " + game_dir.string(); return false; }
    if (!(g_original = guest::load_module(*file, false, error))) return false;
    game::g_widen_original = &reference::widen_original;

    const char* const v = std::getenv("IJH_PORT");
    const std::string_view mode = v ? v : "native";
    if (mode == "original") return true;
    g_compares = mode == "compare";
    if (g_compares) port::rehearsal::prepare();                   // copies the code before anything is changed in it
    port::files::install_in_original();
    if (g_compares) port::journal::install();
    port::install(g_compares ? port::Mode::Compare : port::Mode::Native);
    return true;
}
bool run_program(std::string& error) { return guest::start_main(*g_original, 0x100000, error); }
bool report_comparison() {
    if (!g_compares) return true;
    bool good = true;
    uint64_t compared = 0;
    for (const auto& r : port::results()) {
        if (r.shown_by) { std::cout << std::format("port check: {:#x} {}: {} calls, shown by {:#x}\n", r.where, r.name, r.calls, r.shown_by); continue; }
        std::cout << std::format("port check: {:#x} {}: {} calls, {} compared, {} different{}\n", r.where, r.name, r.calls, r.compared, r.different, r.compared ? r.by_chance ? std::format(", {} left to chance by the original", r.by_chance) : "" : " (NOT REACHED)");
        compared += r.compared;
        if (r.different) good = false;
    }
    if (!compared) good = false;                         // nothing was proven
    return good;
}
} // namespace ijh::app
