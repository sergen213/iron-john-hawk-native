#include <clocale>
#include <cmath>
#include <cstdlib>
#include <gtest/gtest.h>
#include <iterator>
#include <set>
#include <sys/stat.h>
#include <unistd.h>
#include "core/atomic_file.h"
#include "core/config.h"
#include "core/paths.h"
#include "support/folder.h"

namespace fs = std::filesystem;
using namespace ijh;

namespace {
class Core : public testing::Test {
protected:
    test::Folder dir;
};
std::string text_of(const Settings& s) { // every setting as it is written to a file
    test::Folder dir;
    EXPECT_TRUE(s.save(dir / "c.ini"));
    return test::contents(dir / "c.ini");
}
} // namespace

TEST_F(Core, ResolveIgnoresAsciiCaseAndSlashStyle) {
    dir.put("Levels/Level1.x13", "x");
    EXPECT_EQ(resolve_nocase(dir.path(), "levels\\LEVEL1.X13"), dir / "Levels/Level1.x13");
    EXPECT_EQ(resolve_nocase(dir, "./LEVELS//level1.x13"), dir / "Levels/Level1.x13");
    EXPECT_EQ(resolve_nocase(dir.path(), "levels\\new.x13"), std::nullopt);
    EXPECT_EQ(resolve_nocase(dir.path(), "levels\\New.x13", true), dir / "Levels/New.x13");
    EXPECT_EQ(resolve_nocase(dir, "nowhere\\new.x13", true), std::nullopt);
}
TEST_F(Core, ResolveRejectsEscapes) {
    dir.put("in/a", "x");
    dir.put("b", "x");
    for (const char* p : {"..\\b", "a\\..\\..\\b", "/etc/passwd", "\\b", "C:\\b", "C:b", "a:stream"}) EXPECT_EQ(resolve_nocase(dir / "in", p, true), std::nullopt) << p;
}
// strcasecmp() treats 'I' and 'i' as different letters once an application called setlocale() in Turkey.
TEST_F(Core, ResolveIsIndependentOfTurkishLocale) {
    dir.put("MPlevels/MPLEVEL1.X13", "x");
    if (!std::setlocale(LC_ALL, "tr_TR.UTF-8")) GTEST_SKIP() << "tr_TR.UTF-8 is not installed";
    const auto found = resolve_nocase(dir, "mplevels\\mplevel1.x13");
    std::setlocale(LC_ALL, "C");
    EXPECT_EQ(found, dir / "MPlevels/MPLEVEL1.X13");
}
TEST_F(Core, PathsIgnoreRelativeXdgVariables) {
    ::setenv("HOME", "/home/someone", 1);
    ::setenv("XDG_DATA_HOME", "relative", 1);
    ::setenv("XDG_CONFIG_HOME", "/etc/xdg-test", 1);
    const Paths p = Paths::from_environment();
    EXPECT_EQ(p.data, "/home/someone/.local/share/ijh-native");
    EXPECT_EQ(p.config_file(), "/etc/xdg-test/ijh-native/config.ini");
}
TEST_F(Core, SettingsRoundTripKeepsUnknownKeys) {
    const fs::path file = dir.put("sub/config.ini", "[future]\noption = 7\nbroken line\n[launcher]\nlanguage = de\n");
    Settings s = Settings::load(file);
    EXPECT_EQ(s.launcher_language, "de");
    s.game_dir = "/oyunlar/Türkçe klasör/Größe = 1";
    s.mouse_sensitivity = 1.25;
    s.window_mode = WindowMode::Fullscreen;
    ASSERT_TRUE(s.save(file));
    const Settings again = Settings::load(file);
    EXPECT_EQ(again.game_dir, s.game_dir);
    EXPECT_EQ(again.mouse_sensitivity, 1.25);
    EXPECT_EQ(again.window_mode, WindowMode::Fullscreen);
    IniFile ini;
    ini.load(file);
    EXPECT_EQ(ini.get("future.option"), "7");
    EXPECT_EQ(std::distance(fs::directory_iterator(file.parent_path()), {}), 1);
}
TEST_F(Core, EverySettingSurvivesTheFile) {
    // Values that differ from the defaults, all of them valid.
    const std::pair<const char*, const char*> values[] = {
        {"game.directory", "/a b/ç"}, {"game.saves", "/s"}, {"display.renderer", "opengl"}, {"display.window_mode", "windowed"}, {"display.width", "1234"},
        {"display.height", "777"}, {"display.display", "2"}, {"display.aspect", "21:9"}, {"display.filter", "integer"}, {"display.vsync", "false"},
        {"display.fps_limit", "90"}, {"display.background_fps", "7"}, {"display.gamma", "1.1"}, {"display.contrast", "0.9"}, {"display.saturation", "0.25"},
        {"display.sharpness", "33"}, {"graphics.enhanced", "true"}, {"graphics.background_upscaler", "xbrz"}, {"graphics.sprite_upscaler", "off"},
        {"graphics.upscale_factor", "2"}, {"graphics.smooth_edges", "false"}, {"graphics.smooth_motion", "false"}, {"graphics.camera", "pixel-perfect"},
        {"graphics.camera_smoothing", "12"}, {"graphics.lighting", "high"}, {"graphics.shadows", "original"}, {"graphics.shadow_opacity", "55"},
        {"graphics.shadow_softness", "66"}, {"graphics.contact_shadows", "77"}, {"audio.master", "1"}, {"audio.music", "2"}, {"audio.effects", "3"},
        {"audio.voice", "4"}, {"audio.device", "Speakers = left"}, {"input.mouse_sensitivity", "2.5"}, {"input.controller", "false"},
        {"input.stick_dead_zone", "5"}, {"input.stick_curve", "2"}, {"input.stick_snap", "false"}, {"input.stick_direct", "true"}, {"input.rumble", "9"},
        {"gameplay.skip_intro", "true"}, {"gameplay.autosaves", "3"}, {"launcher.skip", "true"}, {"launcher.language", "tr"}, {"launcher.theme", "dark"}, {"launcher.scale", "150"},
        {"debug.log_level", "debug"}, {"debug.overlay", "true"}};
    Settings s;
    std::set<std::string> known;
    for (const auto& [key, value] : values) {
        const std::string before = text_of(s);
        EXPECT_TRUE(s.set(key, value)) << key;
        EXPECT_NE(text_of(s), before) << key << " has no effect";
        known.insert(key);
    }
    s.keys = {{"jump", "J|Mouse Middle"}, {"always_run", ""}};
    s.buttons = {{"shoot", "righttrigger"}};
    ASSERT_TRUE(s.save(dir / "c.ini"));
    const Settings again = Settings::load(dir / "c.ini");
    EXPECT_EQ(text_of(again), text_of(s));
    EXPECT_EQ(again.keys, s.keys); EXPECT_EQ(again.buttons, s.buttons);
    IniFile ini;
    ASSERT_TRUE(ini.load(dir / "c.ini"));
    for (const auto& [key, value] : values) EXPECT_EQ(ini.get(key), value) << key;
    size_t written = 0;
    for (const char* section : {"game", "display", "graphics", "audio", "input", "gameplay", "launcher", "debug"}) written += ini.section(section).size();
    EXPECT_EQ(written, known.size()) << "a setting is missing in this test";
}
TEST_F(Core, SetRefusesWhatItDoesNotUnderstand) {
    Settings s;
    const std::string before = text_of(s);
    for (const auto& [key, value] : {std::pair{"display.aspect", "4:3"}, {"display.vsync", "maybe"}, {"display.width", "12x"}, {"display.width", ""},
                                     {"display.gamma", "nan"}, {"display.nothing", "1"}, {"aspect", "16:9"}, {"", ""}, {"keys.jump", "J"}})
        EXPECT_FALSE(s.set(key, value)) << key << "=" << value;
    EXPECT_EQ(text_of(s), before);
    EXPECT_TRUE(s.set("display.fps_limit", "99999")); // numbers are brought into their range
    EXPECT_EQ(s.fps_limit, 1000);
    EXPECT_TRUE(s.set("graphics.upscale_factor", "1"));
    EXPECT_EQ(s.upscale_factor, 2);
}
// Presets change how the game is shown and nothing else, and Classic is what a new user gets.
TEST_F(Core, PresetsLeaveOtherSettingsAlone) {
    using enum Settings::Preset;
    const auto without_look = [](Settings s) { s.apply(Classic); return text_of(s); };
    Settings mine;
    mine.game_dir = "/game"; mine.save_dir = "/saves"; mine.music_volume = 40; mine.fps_limit = 90; mine.window_mode = WindowMode::Windowed; mine.renderer = Backend::OpenGL;
    mine.vsync = false; mine.autosaves = 3; mine.stick_direct = true; mine.launcher_language = "tr"; mine.keys = {{"jump", "J"}};
    std::set<std::string> looks;
    for (const auto preset : {Classic, Low, Medium, High, Ultra, SteamDeck}) {
        Settings s = mine;
        s.apply(preset);
        EXPECT_EQ(s.enhanced, preset != Classic);
        EXPECT_EQ(without_look(s), without_look(mine));
        EXPECT_EQ(s.music_volume, 40); EXPECT_EQ(s.fps_limit, 90); EXPECT_EQ(s.window_mode, WindowMode::Windowed); EXPECT_EQ(s.autosaves, 3); EXPECT_EQ(s.keys, mine.keys);
        looks.insert(text_of(s));
        Settings twice = s;
        twice.apply(preset);
        EXPECT_EQ(text_of(twice), text_of(s));
    }
    EXPECT_EQ(looks.size(), 6u); // no two of them are the same
    Settings back;
    back.apply(Ultra);
    back.apply(Classic);
    EXPECT_EQ(text_of(back), text_of(Settings{}));
}
TEST_F(Core, SettingsKeepDefaultsForGarbage) {
    dir.put("c.ini", "[input]\nmouse_sensitivity = nan\n[display]\nvsync = maybe\nfps_limit = 99999\ngamma = 9\nwidth = 12x\nrenderer = metal\n[graphics]\nupscale_factor = -3\n");
    const Settings s = Settings::load(dir / "c.ini");
    EXPECT_EQ(s.mouse_sensitivity, 1.0);
    EXPECT_TRUE(s.vsync);
    EXPECT_EQ(s.fps_limit, 1000);
    EXPECT_EQ(s.gamma, 2.0);
    EXPECT_EQ(s.width, 0);
    EXPECT_EQ(s.renderer, Backend::Auto);
    EXPECT_EQ(s.upscale_factor, 2);
}
TEST_F(Core, DamagedSettingsFileIsNoObstacle) {
    std::string noise;
    for (int i = 0; i < 5000; ++i) noise += char(i * 7919 >> 3);
    for (const std::string& text : {std::string(), noise, std::string("[display\nvsync=false\n=\n[]\nx\n"), std::string(100'000, '['), std::string("\0\0\0", 3)}) {
        dir.put("c.ini", text);
        Settings s = Settings::load(dir / "c.ini");
        s.width = 800;
        ASSERT_TRUE(s.save(dir / "c.ini"));
        EXPECT_EQ(Settings::load(dir / "c.ini").width, 800);
    }
    EXPECT_EQ(text_of(Settings::load(dir / "missing.ini")), text_of(Settings{}));
}
TEST_F(Core, AtomicWriteFollowsSymlinkAndKeepsOldFileOnFailure) {
    dir.put("dotfiles/config.ini", "old");
    fs::create_symlink("dotfiles/config.ini", dir / "link.ini");
    ASSERT_TRUE(write_file_atomic(dir / "link.ini", "new"));
    EXPECT_TRUE(fs::is_symlink(dir / "link.ini"));
    EXPECT_EQ(test::contents(dir / "dotfiles/config.ini"), "new");
    fs::create_directories(dir / "occupied/x");
    EXPECT_FALSE(write_file_atomic(dir / "occupied", "data"));
    EXPECT_TRUE(fs::exists(dir / "occupied/x"));
    EXPECT_EQ(std::distance(fs::directory_iterator(dir.path()), {}), 3);
}
TEST_F(Core, FailedWriteKeepsTheOldSettings) {
    if (::geteuid() == 0) GTEST_SKIP() << "root may write everywhere";
    dir.put("config/config.ini", "[display]\nwidth = 640\n");
    ASSERT_EQ(::chmod((dir / "config").c_str(), 0555), 0);
    Settings s;
    s.width = 800;
    EXPECT_FALSE(s.save(dir / "config/config.ini"));
    ::chmod((dir / "config").c_str(), 0755);
    EXPECT_EQ(Settings::load(dir / "config/config.ini").width, 640);
    EXPECT_EQ(std::distance(fs::directory_iterator(dir / "config"), {}), 1);
}
