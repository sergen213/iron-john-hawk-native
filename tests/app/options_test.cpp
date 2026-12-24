#include "app/options.h"
#include "support/folder.h"
#include <gtest/gtest.h>
#include <set>

using namespace ijh;
namespace {
class Options : public testing::Test {
protected:
    test::Folder folder;
    Paths paths;
    Settings settings;
    app::CommandLine parse(std::vector<std::string> args) {
        args.insert(args.begin(), {"ijh-native", "--config-dir", folder.path().string()});
        std::vector<char*> argv;
        for (auto& a : args) argv.push_back(a.data());
        paths = {};
        return app::parse(int(argv.size()), argv.data(), paths, settings);
    }
};
} // namespace

TEST_F(Options, OverrideTheConfigurationFileForThisRunOnly) {
    folder.put("config.ini", "[display]\naspect = 16:9\nfps_limit = 75\n[audio]\nmusic = 30\n");
    EXPECT_EQ(parse({"--aspect", "32:9", "--data-dir", "/data"}).error, "");
    EXPECT_EQ(settings.aspect, Aspect::Wide32x9); EXPECT_EQ(settings.fps_limit, 75); EXPECT_EQ(settings.music_volume, 30);
    EXPECT_EQ(paths.config, folder.path()); EXPECT_EQ(paths.data, "/data");
    EXPECT_NE(test::contents(folder / "config.ini").find("aspect = 16:9"), std::string::npos);
    parse({});
    EXPECT_EQ(settings.aspect, Aspect::Wide16x9);
}
TEST_F(Options, BothWaysToGiveAValue) {
    for (const auto& args : {std::vector<std::string>{"--resolution", "1920x1080", "--renderer", "opengl", "--set", "graphics.camera_smoothing=40"}, {"--resolution=1920x1080", "--renderer=opengl", "--set=graphics.camera_smoothing=40"}, {"--resolution", "1920x1080", "--renderer", "opengl", "--set", "graphics.camera_smoothing", "40"}}) {
        EXPECT_EQ(parse(args).error, "");
        EXPECT_EQ(settings.width, 1920); EXPECT_EQ(settings.height, 1080); EXPECT_EQ(settings.renderer, Backend::OpenGL); EXPECT_EQ(settings.camera_smoothing, 40);
    }
    EXPECT_EQ(parse({"--game-dir=/a=b"}).error, "");
    EXPECT_EQ(settings.game_dir, "/a=b");
}
TEST_F(Options, MistakesAreNamed) {
    for (const auto& [args, part] : std::initializer_list<std::pair<std::vector<std::string>, const char*>>{
             {{"--nonsense"}, "--nonsense"}, {{"--aspect"}, "--aspect"}, {{"--aspect", "4:3"}, "4:3"}, {{"--resolution", "1920"}, "1920x1080"}, {{"--resolution", "axb"}, "a"},
             {{"--preset", "best"}, "best"}, {{"--set", "display.nothing=1"}, "1"}, {{"--set", "display.vsync"}, "value"}, {{"--level", "999"}, "999"}, {{"--level", "beach"}, "beach"},
             {{"--load", "x"}, "x"}, {{"--load", "-1"}, "-1"}, {{"--load", "1", "--level", "101"}, "exclude"}, {{"--log-level", "loud"}, "loud"}, {{"--benchmark", "long"}, "long"}, {{"--inspect-everything"}, "--inspect-everything"}, {{"file"}, "file"}})
        EXPECT_NE(parse(args).error.find(part), std::string::npos) << args[0] << ": " << parse(args).error;
}
TEST_F(Options, WhatToDo) {
    EXPECT_TRUE(parse({"--help"}).help); EXPECT_TRUE(parse({"--version"}).version); EXPECT_TRUE(parse({"--launcher"}).launcher); EXPECT_TRUE(parse({"--diagnostics"}).diagnostics);
    auto c = parse({"--self-test-json", "/x.json"});
    EXPECT_TRUE(c.self_test); EXPECT_EQ(c.self_test_json, "/x.json");
    EXPECT_EQ(parse({"--benchmark"}).benchmark_seconds, 20); EXPECT_EQ(parse({"--benchmark", "5"}).benchmark_seconds, 5);
    c = parse({"--benchmark", "--classic"});
    EXPECT_TRUE(c.benchmark); EXPECT_EQ(c.benchmark_seconds, 20); EXPECT_FALSE(settings.enhanced);
    c = parse({"--headless", "--script", "a.txt", "--output", "out", "--level", "302", "--check-scene"});
    EXPECT_TRUE(c.headless); EXPECT_TRUE(c.check_scene); EXPECT_EQ(c.script, "a.txt"); EXPECT_EQ(c.output_dir, "out");
    EXPECT_EQ(c.game_arguments, "LEVELS\\3DESERT\\SUBWORLD\\LEVEL.TXT");
    EXPECT_EQ(parse({"--load", "3"}).load_slot, 3);
    EXPECT_EQ(parse({"--inspect-resources", "*.WAV"}).inspect, (std::vector<std::string>{"list", "*.WAV"}));
}
TEST_F(Options, PresetsAndLaterOptionsWin) {
    parse({"--preset", "ultra", "--lighting-quality", "low", "--shadow-quality", "original", "--upscaler", "xbrz"});
    EXPECT_TRUE(settings.enhanced); EXPECT_EQ(settings.lighting, Level::Low); EXPECT_EQ(settings.shadows, Shadows::Original);
    EXPECT_EQ(settings.background_upscaler, Upscaler::Xbrz); EXPECT_EQ(settings.sprite_upscaler, Upscaler::Xbrz);
    parse({"--lighting-quality", "high", "--preset", "low"});
    EXPECT_EQ(settings.lighting, Level::Off);
    folder.put("config.ini", "[graphics]\nenhanced = true\n");
    parse({"--classic"}); EXPECT_FALSE(settings.enhanced);
}
TEST_F(Options, SafeModeIgnoresEverythingRisky) {
    folder.put("config.ini", "[display]\nrenderer = vulkan\nwindow_mode = fullscreen\nwidth = 7680\nheight = 4320\nvsync = false\n[graphics]\nenhanced = true\n[game]\ndirectory = /game\n[audio]\nmusic = 30\n");
    EXPECT_TRUE(parse({"--safe-mode"}).safe_mode);
    EXPECT_EQ(settings.renderer, Backend::OpenGL); EXPECT_EQ(settings.window_mode, WindowMode::Windowed); EXPECT_EQ(settings.width, 1280); EXPECT_FALSE(settings.enhanced); EXPECT_TRUE(settings.vsync);
    EXPECT_EQ(settings.game_dir, "/game"); EXPECT_EQ(settings.music_volume, 30);
}
TEST_F(Options, EveryOptionOfTheHelpExists) {
    // Those of the importer and of the enhancement cache are taken before the rest is looked at.
    const std::set<std::string> elsewhere{"--import-media", "--inspect-media", "--import-iso", "--import-cue", "--import-archive", "--import-installer", "--list-installations", "--validate-assets",
                                          "--verify-installation", "--repair-installation", "--supplement-installation", "--generate-enhancements", "--rebuild-enhancement-cache", "--clear-enhancement-cache"};
    const std::string help = app::kHelp;
    int count = 0;
    for (size_t at = 0; (at = help.find("--", at)) != help.npos;) {
        const size_t end = help.find_first_not_of("abcdefghijklmnopqrstuvwxyz-", at);
        const std::string option = help.substr(at, end - at);
        at = end;
        if (elsewhere.contains(option)) continue;
        ++count;
        EXPECT_EQ(parse({option, "1"}).error.find("unknown option: " + option), std::string::npos) << option;
    }
    EXPECT_GT(count, 40);
}
