#include "app/session.h"
#include "core/log.h"
#include "game/game.h"
#include "game/saves.h"
#include "input/game_view.h"
#include "port/port.h"
#include "runtime/guest.h"
#include "scene/scene.h"

namespace fs = std::filesystem;
namespace ijh::app {
bool start_game(const SessionOptions& o, win32::Host& host, std::string& error) {
    if (!guest::init_memory()) { error = "The memory below 4 GiB that the game needs is not available."; return false; }
    std::error_code ec;
    fs::create_directories(o.save_dir, ec);
    if (ec) { error = "cannot create " + o.save_dir.string() + ": " + ec.message(); return false; }

    win32::Options w;
    w.game_dir = o.settings.game_dir;
    w.overlay_dir = o.save_dir;
    w.arguments = o.arguments;
    w.master_volume = o.settings.master_volume; w.music_volume = o.settings.music_volume; w.effects_volume = o.settings.effects_volume; w.voice_volume = o.settings.voice_volume;
    w.skip_intro = o.settings.skip_intro;
    w.audio_device = o.settings.audio_device;
    win32::install(w, host);
    game::write_configuration(o.save_dir, o.settings);

    const auto file = resolve_nocase(o.settings.game_dir, "ijwin.exe");
    if (!file) { error = "ijwin.exe was not found in " + o.settings.game_dir.string(); return false; }
    const auto game = guest::load_module(*file, false, error);
    if (!game) return false;
    port::install(port::mode_from_environment());
    game::install_messages();
    input::install_probe();
    scene::install();
    scene::set_enabled(o.settings.enhanced || o.check_scene);
    scene::set_check(o.check_scene);
    game::install_view(o.view_width);
    game::install_timing(o.settings);
    if (!game::install_saves({o.save_dir, o.paths.data / "save-backups", o.settings.autosaves, o.load_slot}, host, error)) return false;
    return guest::start_main(*game, 0x100000, error);
}
} // namespace ijh::app
