#include "core/atomic_file.h"
#include "game/game.h"

namespace fs = std::filesystem;
namespace ijh::game {
void write_configuration(const fs::path& dir, const Settings&) {
    const fs::path file = dir / "IronJohn.INI";
    IniFile ini;
    ini.load(file);
    // D: is the disc and shows the same merged folder, so every path the game derives from it works.
    ini.set("Paths.CDDPath", "D:\\");
    ini.set("Options.MaxDiskUsed", "0");               // no copies of level archives next to the saved games; the disc is as fast
    ini.save(file);
    // The game looks for this file on the disc before it plays (0x418144). Imports of an installed folder lack it.
    std::error_code ec;
    if (!fs::exists(dir / "IRONJOHN.ICO", ec)) write_file_atomic(dir / "IRONJOHN.ICO", "");
}
} // namespace ijh::game
