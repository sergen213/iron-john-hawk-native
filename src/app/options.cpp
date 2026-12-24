#include "app/options.h"
#include "core/log.h"
#include "enhance/generate.h"
#include "game/game.h"
#include <algorithm>
#include <charconv>
#include <cstring>

namespace ijh::app {
const char* const kHelp = R"(ijh-native: plays your own copy of Iron John Hawk: The Shards of Power on Linux

Start
  --launcher                    open the launcher
  --skip-launcher               start the game directly
  --game-dir DIR                use this installation
  --data-dir DIR                imported games and saves (default $XDG_DATA_HOME/ijh-native)
  --save-dir DIR                saved games
  --config-dir DIR              settings (default $XDG_CONFIG_HOME/ijh-native)
  --classic | --enhanced        original look, or modern presentation (the same as --preset high)
  --preset classic|low|medium|high|ultra|deck
  --safe-mode                   OpenGL, windowed, original look; ignores the display settings

Display
  --renderer auto|vulkan|opengl
  --resolution WxH              window size
  --display N
  --windowed | --borderless | --fullscreen
  --vsync on|off
  --fps-limit N                 0 = no limit
  --aspect original|16:9|21:9|32:9|auto
  --filter nearest|smooth|integer

Enhanced picture
  --upscaler off|smooth|sharp|xbrz      for the background and the figures
  --upscale-factor 2|3|4
  --lighting-quality off|low|medium|high
  --shadow-quality original|soft
  --camera-smoothing 0..100
  --generate-enhancements       enlarge all pictures of the game now instead of while playing
  --rebuild-enhancement-cache   the same, from the beginning
  --clear-enhancement-cache

Other
  --controller on|off
  --language en|de|tr           of the launcher
  --set KEY=VALUE               any setting of the configuration file, for this run only

Installation
  --import-media PATH           import a disc image, archive, CD-ROM or folder
  --inspect-media [PATH]        what a medium holds
  --import-iso FILE | --import-cue FILE | --import-archive FILE | --import-installer FILE
  --list-installations
  --validate-assets             quick check of the game files
  --verify-installation         full check with checksums
  --repair-installation [MEDIA] restore damaged files
  --supplement-installation MEDIA   add parts that were missing, e.g. the music

Diagnostics
  --self-test                   check this computer and the installation
  --self-test-json FILE         also write the results as JSON
  --benchmark [SECONDS]         measure presentation
  --diagnostics                 print a report
  --export-diagnostics FILE     write a report without personal or game data
  --debug | --log-level trace|debug|info|warn|error
  --script FILE [--output DIR] [--headless]   run a test script
  --level N                     start in this level, 101 to 803 (docs/level-compatibility.md)
  --load N                      continue saved game N: 0 to 5, automatic ones from 100
  --record FILE | --replay FILE the original program's own recording of the input
  --inspect-resources [PATTERN] list the game's resources; --inspect-levels and --inspect-animations
                                only these; ijh-resources does much more
  --state-log FILE              one line per game step about all objects; equal files mean equal games
  --check-scene                 compare the scene captured for the enhanced picture with the original pixels
  --version | --help
)";

CommandLine parse(int argc, char** argv, Paths& paths, Settings& s) {
    CommandLine c;
    // "--option=value" is the same as "--option value".
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        const auto eq = a.find('=');
        if (a.starts_with("--") && eq != a.npos) { args.emplace_back(a.substr(0, eq)); args.emplace_back(a.substr(eq + 1)); }
        else args.emplace_back(a);
    }
    c.arguments = args;
    const auto value = [&](size_t& i) -> std::string {
        if (i + 1 < args.size()) return args[++i];
        c.error = args[i] + " needs a value";
        return {};
    };
    const auto number = [&](const std::string& t, int& out) {
        const auto [p, ec] = std::from_chars(t.data(), t.data() + t.size(), out);
        if (ec != std::errc{} || p != t.data() + t.size()) c.error = "not a number: " + t;
    };
    // Directories first, because they decide which configuration file is read.
    for (size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--config-dir") paths.config = value(i);
        else if (args[i] == "--data-dir") paths.data = value(i);
    }
    s = Settings::load(paths.config_file());
    log::set_level(s.log_level);

    struct Shortcut { std::string_view option, key, fixed; };   // fixed: the option itself is the value
    static constexpr Shortcut shortcuts[] = {
        {"--game-dir", "game.directory", {}}, {"--save-dir", "game.saves", {}},
        {"--renderer", "display.renderer", {}}, {"--display", "display.display", {}}, {"--vsync", "display.vsync", {}},
        {"--fps-limit", "display.fps_limit", {}}, {"--aspect", "display.aspect", {}}, {"--filter", "display.filter", {}},
        {"--windowed", "display.window_mode", "windowed"}, {"--borderless", "display.window_mode", "borderless"}, {"--fullscreen", "display.window_mode", "fullscreen"},
        {"--upscale-factor", "graphics.upscale_factor", {}}, {"--lighting-quality", "graphics.lighting", {}},
        {"--shadow-quality", "graphics.shadows", {}}, {"--camera-smoothing", "graphics.camera_smoothing", {}},
        {"--controller", "input.controller", {}}, {"--language", "launcher.language", {}}, {"--log-level", "debug.log_level", {}}};
    const auto set = [&](std::string_view option, std::string_view key, std::string_view v) {
        if (c.error.empty() && !s.set(key, v)) c.error = std::string(option) + ": not understood: " + std::string(v);
    };

    for (size_t i = 0; i < args.size() && c.error.empty(); ++i) {
        const std::string& a = args[i];
        if (const auto k = std::ranges::find(shortcuts, a, &Shortcut::option); k != std::end(shortcuts)) set(a, k->key, k->fixed.empty() ? value(i) : std::string(k->fixed));
        else if (a == "--config-dir" || a == "--data-dir") ++i;
        else if (a == "--help" || a == "-h") c.help = true;
        else if (a == "--version") c.version = true;
        else if (a == "--launcher") c.launcher = true;
        else if (a == "--skip-launcher") c.launcher = false;
        else if (a == "--classic") s.apply(Settings::Preset::Classic);
        else if (a == "--enhanced") s.apply(Settings::Preset::High);
        else if (a == "--preset") {
            const auto v = value(i);
            constexpr std::string_view names[] = {"classic", "low", "medium", "high", "ultra", "deck"};
            const auto n = std::ranges::find(names, v);
            if (n == std::end(names)) c.error = "unknown preset: " + v; else s.apply(Settings::Preset(n - names));
        }
        else if (a == "--safe-mode") c.safe_mode = true;
        else if (a == "--resolution") {
            const auto v = value(i);
            const auto x = v.find('x');
            if (x == v.npos) c.error = "a resolution looks like 1920x1080";
            else { set(a, "display.width", v.substr(0, x)); set(a, "display.height", v.substr(x + 1)); }
        }
        else if (a == "--upscaler") { const auto v = value(i); set(a, "graphics.background_upscaler", v); set(a, "graphics.sprite_upscaler", v); }
        else if (a == "--set") { // "KEY=VALUE" or "KEY VALUE"
            const auto v = value(i);
            const auto eq = v.find('=');
            if (eq == v.npos) set(v, v, value(i)); else set(v.substr(0, eq), v.substr(0, eq), v.substr(eq + 1));
        }
        else if (a == "--self-test") c.self_test = true;
        else if (a == "--self-test-json") { c.self_test = true; c.self_test_json = value(i); }
        else if (a == "--benchmark") { c.benchmark = true; if (i + 1 < args.size() && !args[i + 1].starts_with("--")) number(value(i), c.benchmark_seconds); }
        else if (a == "--diagnostics") c.diagnostics = true;
        else if (a == "--export-diagnostics") c.export_diagnostics = value(i);
        else if (a == "--debug") { s.log_level = "debug"; s.overlay = true; }
        else if (a == "--script") c.script = value(i);
        else if (a == "--output") c.output_dir = value(i);
        else if (a == "--headless") c.headless = true;
        else if (a == "--load") {
            number(value(i), c.load_slot);
            if (c.error.empty() && (c.load_slot < 0 || c.load_slot > 99999)) c.error = "no such saved game: " + args[i];
        }
        else if (a == "--level") {
            const auto v = value(i);
            c.game_arguments = game::level_file(std::atoi(v.c_str()));
            if (c.game_arguments.empty() && c.error.empty()) c.error = "unknown level: " + v;
        }
        else if (a == "--record") c.record = value(i);
        else if (a == "--replay") c.replay = value(i);
        else if (a == "--state-log") c.state_log = value(i);
        else if (a == "--check-scene") c.check_scene = true;
        else if (a.starts_with("--inspect-") && a != "--inspect-media") {
            const std::string_view what = std::string_view(a).substr(10);
            std::string pattern = i + 1 < args.size() && !args[i + 1].starts_with("--") ? args[++i] : "";
            if (what == "levels" && pattern.empty()) pattern = "*LEVEL.Y";
            else if (what == "animations" && pattern.empty()) pattern = "*.GAV";
            else if (what != "resources" && what != "levels" && what != "animations") c.error = "unknown option: " + a;
            c.inspect = {"list"};
            if (!pattern.empty()) c.inspect.push_back(pattern);
        }
        else if (enhance::is_command(a)) {}                   // main() runs it with these settings
        else if (a == "--threads") value(i);                  // for it
        else c.error = "unknown option: " + a;
    }
    if (c.load_slot >= 0 && !c.game_arguments.empty()) c.error = "--load and --level exclude each other";
    if (!log::set_level(s.log_level)) c.error = "unknown log level: " + s.log_level;
    if (c.safe_mode) {
        s.apply(Settings::Preset::Classic);
        s.renderer = Backend::OpenGL; s.window_mode = WindowMode::Windowed; s.width = 1280; s.height = 800;
        s.vsync = true; s.fps_limit = 60; s.controller = false;
    }
    return c;
}
} // namespace ijh::app
