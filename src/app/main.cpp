#include "app/diagnostics.h"
#include "app/display.h"
#include "app/options.h"
#include "app/script.h"
#include "app/session.h"
#include "core/log.h"
#include "enhance/generate.h"
#include "game/game.h"
#include "installer/cli.h"
#include "installer/installer.h"
#include "port/port.h"
#include "runtime/guest.h"
#include "scene/scene.h"
#include "version.h"
#include <SDL3/SDL.h>
#include <csignal>
#include <iostream>
#include <fstream>
#include <sys/file.h>
#include <fcntl.h>
#include <thread>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace ijh;
namespace {
fs::path sibling(const char* name) { std::error_code ec; return fs::read_symlink("/proc/self/exe", ec).parent_path() / name; }

int run_launcher(const std::vector<std::string>& args) {
    const fs::path p = sibling("ijh-launcher");
    if (!fs::exists(p)) return -1;
    std::vector<char*> argv{const_cast<char*>(p.c_str())};
    for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    execv(p.c_str(), argv.data());
    return -1;
}
int fail(const std::string& message, bool window) {
    log::error(log::Cat::App, "{}", message);
    if (window) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Iron John Hawk: The Shards of Power", message.c_str(), nullptr);
    return 1;
}
struct NullHost final : win32::Host {
    app::FrameStore frames;
    void present(const win32::Frame& f) override { frames.store(f); }
    int message_box(std::string_view t, std::string_view, uint32_t) override { log::warn(log::Cat::App, "message box: {}", t); return 1; }
};
// Leaves the loading picture and lets the level run for two seconds.
constexpr const char* kBenchmarkScript = "level\nsteps 30\nmark ready\n";
int run_resources(std::vector<std::string> args, const fs::path& game_dir) { // the tool next to this program
    std::error_code ec;
    std::string tool = (fs::read_symlink("/proc/self/exe", ec).parent_path() / "ijh-resources").string(), option = "--game-dir", dir = game_dir.string();
    std::vector<char*> argv{tool.data()};
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(option.data()); argv.push_back(dir.data()); argv.push_back(nullptr);
    execv(tool.c_str(), argv.data());
    std::cerr << "ijh-resources is not installed next to ijh-native.\n";
    return 1;
}
std::string g_crash;
} // namespace

int main(int argc, char** argv) {
    guest::init_memory(); // a failure is reported when the game or the self-test needs it
    Paths paths = Paths::from_environment();
    Settings settings;
    app::CommandLine cl = app::parse(argc, argv, paths, settings);
    if (const auto status = installer::run_cli(cl.arguments, paths)) return *status;
    if (!cl.error.empty()) { std::cerr << cl.error << "\nTry --help.\n"; return 2; }
    if (cl.help) { std::cout << app::kHelp; return 0; }
    if (cl.version) { std::cout << "ijh-native " IJH_VERSION "\n"; return 0; }
    // The launcher reads the same directories; everything else it takes from the configuration file.
    std::vector<std::string> dirs;
    for (int i = 1; i + 1 < argc; ++i)
        if (const std::string_view a = argv[i]; a == "--config-dir" || a == "--data-dir") { dirs.emplace_back(a); dirs.emplace_back(argv[i + 1]); }
    if (cl.launcher) { dirs.insert(dirs.begin(), "--launcher"); run_launcher(dirs); return fail("The launcher is not installed next to ijh-native.", true); }

    if (settings.game_dir.empty())
        for (const auto& i : installer::list_installations(paths)) if (i.version.supported) { settings.game_dir = i.game_dir; break; }
    if (std::ranges::any_of(cl.arguments, [](const auto& a) { return enhance::is_command(a); })) return enhance::run_cli(cl.arguments, settings, paths);
    if (!cl.inspect.empty()) return run_resources(cl.inspect, settings.game_dir);
    if (cl.self_test) return app::self_test(settings, paths, cl.self_test_json);
    if (cl.diagnostics || !cl.export_diagnostics.empty()) {
        const std::string r = app::report(settings, paths);
        if (cl.export_diagnostics.empty()) { std::cout << r; return 0; }
        std::ofstream out(cl.export_diagnostics);
        out << r;
        out.flush();
        return out ? 0 : fail("cannot write " + cl.export_diagnostics.string(), false);
    }
    log::open_file(paths.log_file());
    log::info(log::Cat::App, "ijh-native {}", IJH_VERSION);
    installer::remove_stale_staging(paths);

    if (settings.game_dir.empty()) {
        run_launcher(dirs); // opens the import wizard; does not return when it exists
        return fail("No installation of Iron John Hawk: The Shards of Power was found. Import your disc image with the launcher or --import-media.", !cl.headless);
    }
    const auto version = installer::identify(settings.game_dir);
    if (!version.supported) return fail("This version of the game is not supported: " + version.label + "\n" + settings.game_dir.string(), !cl.headless);

    app::SessionOptions o;
    o.settings = settings; o.paths = paths; o.arguments = cl.game_arguments.empty() && cl.benchmark ? game::level_file(101) : cl.game_arguments; o.check_scene = cl.check_scene; o.load_slot = cl.load_slot;
    o.save_dir = settings.save_dir.empty() ? paths.saves() : settings.save_dir;
    std::error_code ec;
    const fs::path saves = fs::weakly_canonical(o.save_dir, ec), original = fs::weakly_canonical(settings.game_dir, ec);
    if (std::ranges::mismatch(original, saves).in1 == original.end())
        return fail("The save folder must not be the folder of the original game, which is never changed.\nTo use old saves, import them in the launcher.\n" + o.save_dir.string(), !cl.headless);
    // Two running games would overwrite each other's saves.
    fs::create_directories(o.save_dir, ec);
    if (!fs::is_directory(o.save_dir, ec) || access(o.save_dir.c_str(), W_OK) != 0)
        return fail("The save folder cannot be written: " + o.save_dir.string(), !cl.headless);
    const int lock = open((o.save_dir / ".lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644);
    if (lock >= 0 && flock(lock, LOCK_EX | LOCK_NB) != 0) return fail("The game is already running with this save directory.", !cl.headless);

    // The program records and replays by game step; the files have to be on its own drive.
    const fs::path replay = o.save_dir / "REPLAY.REC", record = o.save_dir / "RECORD.REC";
    const auto argument = [&](const char* a) { o.arguments += (o.arguments.empty() ? "" : " ") + std::string(a); };
    if (!cl.replay.empty()) {
        if (!fs::copy_file(cl.replay, replay, fs::copy_options::overwrite_existing, ec)) return fail("cannot read " + cl.replay.string(), false);
        argument("/R REPLAY.REC");
    } else if (!cl.record.empty()) argument("/W RECORD.REC");

    std::signal(SIGTERM, [](int) { guest::request_exit(0); });
    std::signal(SIGINT, [](int) { guest::request_exit(0); });
    // A graphics driver or a compositor that has died can block the main thread for ever. The program still has to end.
    std::thread([] {
        while (!guest::has_exited()) std::this_thread::sleep_for(std::chrono::milliseconds(200));
        std::this_thread::sleep_for(std::chrono::seconds(15));
        log::error(log::Cat::App, "the program did not end by itself within 15 s");
        _exit(1);
    }).detach();
    guest::set_crash_hook([](const char* r) { g_crash = r; });

    if (!cl.state_log.empty()) game::log_states(cl.state_log);
    std::string error;
    std::unique_ptr<app::Display> display;
    std::unique_ptr<NullHost> null_host;
    win32::Host* host;
    if (cl.headless) {
        null_host = std::make_unique<NullHost>();
        host = null_host.get();
    } else {
        display = std::make_unique<app::Display>(settings, paths);
        if (!display->open(error)) return fail("The window could not be opened.\n" + error, true);
        host = display.get();
    }
    o.view_width = game::view_width(settings.aspect, display ? display->window_width() : settings.width, display ? display->window_height() : settings.height);
    if (!app::start_game(o, *host, error)) return fail("The game could not be started.\n" + error, !cl.headless);

    app::FrameStore& frames = display ? display->frames() : null_host->frames;
    std::thread script;
    std::atomic<bool> script_ok{true}, bench_ready{false}, script_done{false};
    if (cl.benchmark) {
        const fs::path f = paths.cache / "benchmark.txt";
        fs::create_directories(paths.cache);
        std::ofstream(f) << kBenchmarkScript;
        script = std::thread([&, f] { if (!app::run_script(f, paths.cache, frames, {}).ok) guest::request_exit(1); bench_ready = true; });
    } else if (!cl.script.empty()) {
        script = std::thread([&] {
            const auto r = app::run_script(cl.script, cl.output_dir.empty() ? fs::path(".") : cl.output_dir, frames, display ? [&](const fs::path& p) { return display->save_window(p); } : std::function<bool(const fs::path&)>{});
            if (!r.ok) { log::error(log::Cat::App, "script: {}", r.error); script_ok = false; guest::request_exit(1); }
            script_done = true;
        });
    }
    int result = 0;
    if (cl.benchmark && display) {
        display->run([&] { return !guest::has_exited() && !bench_ready; });
        display->take_stats();
        const uint64_t before = frames.stored();
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(cl.benchmark_seconds);
        display->run([&] { return !guest::has_exited() && std::chrono::steady_clock::now() < end; }, true);
        result = app::print_benchmark(display->take_stats(), display->renderer_name(), display->window_width(), display->window_height(), frames.stored() - before);
        guest::request_exit(0);
    } else if (display) display->run([] { return !guest::has_exited(); });
    else while (!guest::has_exited()) std::this_thread::sleep_for(std::chrono::milliseconds(20));

    uint32_t code = 0;
    guest::has_exited(&code);
    if (script.joinable()) script.join();
    if (guest::crashed()) {
        // The report is written after the exit flag; give the faulting thread a moment.
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        fail("The game stopped because of an internal error. Your last save is untouched.\n\nLog: " + paths.log_file().string(), !cl.headless && cl.script.empty() && !cl.benchmark);
        result = 1;
    } else if (code != 0 && cl.script.empty() && !cl.benchmark) {
        const std::string why = game::fatal_message();
        fail("The game stopped" + (why.empty() ? " unexpectedly (code " + std::to_string(code) + ")." : ":\n" + why) + "\n\nLog: " + paths.log_file().string(), !cl.headless);
        result = 1;
    }
    if (!cl.replay.empty()) fs::remove(replay, ec);
    if (!cl.record.empty()) {
        if (!fs::copy_file(record, cl.record, fs::copy_options::overwrite_existing, ec)) { log::error(log::Cat::App, "the recording was not saved: {}", ec.message()); script_ok = false; }
        fs::remove(record, ec);
    }
    log::info(log::Cat::App, "game ended with code {} after {} pictures ({} different)", code, frames.stored(), frames.changed());
    if (cl.check_scene) {
        const auto c = scene::check();
        std::cout << std::format("scene check: {} of {} pictures exact, at worst {} pixels differ\n", c.exact, c.pictures, c.worst);
        if (!c.pictures || c.exact != c.pictures) script_ok = false;
    }
    if (port::mode_from_environment() == port::Mode::Compare) {
        uint64_t compared = 0;
        for (const auto& r : port::results()) {
            if (r.shown_by) { std::cout << std::format("port check: {:#x} {}: {} calls, shown by {:#x}\n", r.where, r.name, r.calls, r.shown_by); continue; }
            std::cout << std::format("port check: {:#x} {}: {} calls, {} compared, {} different{}\n", r.where, r.name, r.calls, r.compared, r.different, r.compared ? r.by_chance ? std::format(", {} left to chance by the original", r.by_chance) : "" : " (NOT REACHED)");
            compared += r.compared;
            if (r.different) script_ok = false;
        }
        if (!compared) script_ok = false;                         // nothing was proven
    }
    win32::shutdown();
    if (display) display->close();
    display.release();                                // guest and mirror threads may still call it until the process ends
    if (!script_ok) result = 1;
    // Guest threads may still be blocked in host calls; leave without running destructors under them.
    std::cout.flush();
    _exit(result);
}
