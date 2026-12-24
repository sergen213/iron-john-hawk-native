// Saving and loading with the real program, without a window. Skipped without IJH_GAME_DIR (a complete game folder, only read).
// The test sends script commands through a pipe and looks at the program's memory. To change levels it puts the hero in
// front of an exit; everything after that is done by the program's own scripts.
#include "formats/save.h"
#include "game/saves.h"
#include <algorithm>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <format>
#include <fstream>
#include <functional>
#include <gtest/gtest.h>
#include <map>
#include <set>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

#ifndef IJH_NATIVE
#define IJH_NATIVE ""
#endif

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using namespace ijh::game;
namespace formats = ijh::formats;
namespace {
constexpr uint32_t kHero = 0x47d6e8, kHeading = kHero + 0xd4 + 40 * 2, kHealth = kHero + 0xd4 + 9 * 2;
constexpr uint32_t kLevel = 0x51246c, kPictures = 0x512404, kNextLevel = 0x5123f0;

std::vector<uint8_t> read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
std::map<std::string, std::vector<uint8_t>> contents(const fs::path& folder) {
    std::map<std::string, std::vector<uint8_t>> out;
    if (fs::exists(folder)) for (const auto& e : fs::recursive_directory_iterator(folder)) if (e.is_regular_file()) out[fs::relative(e.path(), folder).string()] = read(e.path());
    return out;
}
std::set<std::string> names(const fs::path& folder) {
    std::set<std::string> out;
    for (const auto& [name, data] : contents(folder)) out.insert(name);
    return out;
}
formats::SavedGame saved(const fs::path& slot) {
    std::string error;
    auto game = formats::parse_saved_game(read(slot / "SAVE.SAV"), error);
    EXPECT_TRUE(game) << slot << ": " << error;
    return game.value_or(formats::SavedGame{});
}

class Game {
public:
    Game(const fs::path& dir, const std::vector<std::string>& options, int autosaves = 0) : dir_(dir) {
        const fs::path pipe = dir / "commands";
        fs::remove(pipe);
        mkfifo(pipe.c_str(), 0600);
        std::vector<std::string> args{IJH_NATIVE, "--data-dir", dir, "--config-dir", dir / "config", "--game-dir", std::getenv("IJH_GAME_DIR"), "--headless", "--script", pipe,
                                      "--output", dir / "out", "--set", "gameplay.autosaves=" + std::to_string(autosaves)};
        args.insert(args.end(), options.begin(), options.end());
        pid_ = fork();
        if (pid_ == 0) {
            signal(SIGXFSZ, SIG_IGN);                        // a file that may not grow is then an error of write()
            setenv("XDG_STATE_HOME", (dir / "state").c_str(), 1);
            setenv("XDG_CACHE_HOME", (dir / "cache").c_str(), 1);
            setenv("SDL_AUDIODRIVER", "dummy", 1);
            setenv("SDL_VIDEODRIVER", "dummy", 1);
            const int log = open((dir / "output.log").c_str(), O_CREAT | O_WRONLY | O_APPEND, 0644);
            dup2(log, 1); dup2(log, 2);
            std::vector<char*> argv;
            for (auto& a : args) argv.push_back(a.data());
            argv.push_back(nullptr);
            execv(argv[0], argv.data());
            _exit(127);
        }
        commands_ = open(pipe.c_str(), O_RDWR | O_CLOEXEC);  // O_RDWR: does not wait for the reader
    }
    ~Game() { kill(); if (commands_ >= 0) close(commands_); }
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;

    void send(std::string_view lines) { const std::string s = std::string(lines) + "\n"; EXPECT_EQ(write(commands_, s.data(), s.size()), ssize_t(s.size())); }
    bool running() { return pid_ > 0 && (waitpid(pid_, &status_, WNOHANG) == 0 || (pid_ = 0)); }
    bool wait(const std::function<bool()>& condition, std::chrono::seconds limit = 300s) {
        for (const auto end = std::chrono::steady_clock::now() + limit; std::chrono::steady_clock::now() < end && running(); std::this_thread::sleep_for(5ms))
            if (condition()) return true;
        return condition();
    }
    template <class T> T get(uint32_t address) {
        T v{};
        if (const int m = open(std::format("/proc/{}/mem", pid_).c_str(), O_RDONLY | O_CLOEXEC); m >= 0) { if (pread(m, &v, sizeof v, address) != sizeof v) v = {}; close(m); }
        return v;
    }
    template <class T> void set(uint32_t address, const T& v) {
        if (const int m = open(std::format("/proc/{}/mem", pid_).c_str(), O_RDWR | O_CLOEXEC); m >= 0) { EXPECT_EQ(pwrite(m, &v, sizeof v, address), ssize_t(sizeof v)); close(m); }
    }
    bool in_level(int id) { return wait([&] { return get<uint16_t>(kLevel) == id && get<uint32_t>(kPictures) >= 2; }); }
    // Every command before this one has been carried out.
    bool done() {
        const std::string name = std::format("done{}.png", ++pictures_);
        send("shot " + name);
        return wait([&] { std::error_code ec; return fs::file_size(dir_ / "out" / name, ec) > 0 && !ec; });
    }
    // Inventory, Save, down to the slot, a name, twice Enter
    void save(int slot, std::string_view name) {
        send("key I\nscreen inventory 60000\nwait 500\nkey S\nscreen dialog 60000\nwait 600");
        for (int i = 0; i < slot; ++i) send("key Down\nwait 120");
        send("key Return\nwait 250");
        for (const char c : name) send(std::format("key {}", c));
        send("wait 150\nkey Return\nwait 400");
    }
    // Holds "forward" in front of an exit until the program loads the next level.
    bool walk_out(std::array<double, 3> place, int heading, int target) {
        send("hold Up");
        const bool left = wait([&, n = 0]() mutable {
            if (get<uint32_t>(kNextLevel) || get<uint16_t>(kLevel) == target) return true;
            if (n++ % 150 == 0) set(kHero + 0x0c, place);
            set(kHeading, int16_t(heading));
            return false;
        }, 120s);
        send("let Up\nlevel");
        return left && in_level(target);
    }
    void limit_files(uint64_t bytes) { const rlimit l{bytes, RLIM_INFINITY}; EXPECT_EQ(prlimit(pid_, RLIMIT_FSIZE, &l, nullptr), 0); }
    void kill() { if (pid_ > 0) { ::kill(pid_, SIGKILL); waitpid(pid_, &status_, 0); pid_ = 0; } }
    int quit() {
        send("quit");
        EXPECT_TRUE(wait([&] { return !running(); })) << "the game did not end";
        return WIFEXITED(status_) ? WEXITSTATUS(status_) : -1;
    }
private:
    fs::path dir_;
    pid_t pid_ = 0;
    int commands_ = -1, status_ = 0, pictures_ = 0;
};

class SavedGames : public testing::Test {
protected:
    void SetUp() override {
        if (!std::getenv("IJH_GAME_DIR")) GTEST_SKIP() << "IJH_GAME_DIR is not set";
        if (!*IJH_NATIVE) GTEST_SKIP() << "built without ijh-native";
        std::string name = (fs::temp_directory_path() / "ijh-game-XXXXXX").string();
        ASSERT_TRUE(mkdtemp(name.data()));
        dir = name;
        slots = dir / "saves/SAVE";
    }
    void TearDown() override {
        if (HasFailure()) std::cout << "kept: " << dir << "\n";
        else if (!dir.empty()) fs::remove_all(dir);
    }
    fs::path slot(int n) const { return slots / saves::slot_name(n); }
    static std::string level(int id) { return std::to_string(id); }
    fs::path dir, slots;
};

// Items and ammunition; 159 is a timer.
constexpr uint32_t kGlobals = 0x50d9e0;
constexpr size_t kFirstItem = 140, kLastItem = 171, kTimer = 159;

class SavedLevel : public SavedGames, public testing::WithParamInterface<int> {};
TEST_P(SavedLevel, SurvivesQuitAndLoad) {
    const int id = GetParam();
    {
        Game g(dir, {"--level", level(id)});
        g.send("level\nsteps 30");                            // the Space key that "level" presses made him jump
        ASSERT_TRUE(g.in_level(id));
        g.save(0, "a");
        ASSERT_TRUE(g.wait([&] { return fs::exists(slot(0) / "SAVE.SAV"); }));
        EXPECT_EQ(g.quit(), 0);
    }
    const auto before = saved(slot(0));
    const auto* hero = before.state.hero();
    ASSERT_TRUE(hero);
    // A new process continues there. The level is alive, so look at once.
    Game g(dir, {"--load", "0"});
    ASSERT_TRUE(g.wait([&] { return g.get<uint32_t>(kPictures) >= 1; }));
    EXPECT_EQ(g.get<uint16_t>(kLevel), id);
    EXPECT_NEAR(g.get<double>(kHero + 0x0c), hero->x, 3);
    EXPECT_NEAR(g.get<double>(kHero + 0x14), hero->y, 3);
    EXPECT_NEAR(g.get<double>(kHero + 0x1c), hero->z, 3);
    EXPECT_EQ(g.get<int16_t>(kHealth), hero->locals[9]);
    for (size_t i = kFirstItem; i <= kLastItem; ++i) {
        if (i == kTimer) continue;
        EXPECT_EQ(g.get<int16_t>(uint32_t(kGlobals + i * 2)), before.state.globals[i]) << "G" << i;
    }
    // It can be saved again.
    g.send("level\nsteps 5");
    g.save(1, "b");
    ASSERT_TRUE(g.wait([&] { return fs::exists(slot(1) / "SAVE.SAV"); }));
    EXPECT_EQ(g.quit(), 0);
    const auto after = saved(slot(1));
    EXPECT_EQ(after.level_path, before.level_path);
    ASSERT_EQ(after.state.maps.size(), before.state.maps.size());
    for (size_t i = 0; i < after.state.maps.size(); ++i) EXPECT_EQ(after.state.maps[i].cells, before.state.maps[i].cells);
    EXPECT_EQ(names(slots), (std::set<std::string>{"00000/SAVE.SAV", "00001/SAVE.SAV"}));
}
INSTANTIATE_TEST_SUITE_P(Levels, SavedLevel, testing::Values(101, 201, 302, 501, 601, 802));

// The way of a player, only with the menus: new game, save, quit; load, next level, overwrite; load again.
TEST_F(SavedGames, MenusOverTwoLevelsAsInTheOriginal) {
    const std::string to_menu = "screen page 60000\nwait 500\nkey Escape\nscreen dialog 60000\nwait 500\n";
    {
        Game g(dir, {});
        g.send(to_menu + "key N\nlevel\nsteps 20");
        ASSERT_TRUE(g.in_level(101));
        g.save(2, "x");
        ASSERT_TRUE(g.wait([&] { return fs::exists(slot(2) / "SAVE.SAV"); }));
        EXPECT_EQ(g.quit(), 0);
    }
    // Exactly what the program itself writes, and nothing of the disc's slot with the same number.
    EXPECT_EQ(names(slots), std::set<std::string>{"00002/SAVE.SAV"});
    EXPECT_FALSE(fs::exists(dir / "save-backups"));
    const auto first = contents(slot(2));
    {
        Game g(dir, {});
        g.send(to_menu + "key L\nwait 700\nkey 3\nlevel\nsteps 10");
        ASSERT_TRUE(g.in_level(101));
        ASSERT_TRUE(g.walk_out({2820, 2700, 135}, 0, 103));
        g.send("steps 20");
        g.save(2, "y");
        ASSERT_TRUE(g.wait([&] { return fs::exists(slot(2) / "00101.LVL"); }));
        EXPECT_EQ(g.quit(), 0);
    }
    EXPECT_EQ(names(slots), (std::set<std::string>{"00002/00101.LVL", "00002/SAVE.SAV"}));
    EXPECT_EQ(saved(slot(2)).state.level_id, 103);
    EXPECT_TRUE(saved(slot(2)).name.starts_with("yx")) << saved(slot(2)).name; // the dialog edits the old name
    // The overwritten game is in a backup.
    ASSERT_TRUE(fs::exists(dir / "save-backups"));
    const auto kept = fs::directory_iterator(dir / "save-backups")->path();
    EXPECT_EQ(contents(kept / "SAVE/00002"), first);

    Game g(dir, {});
    g.send(to_menu + "key L\nwait 700\nkey 3\nlevel\nsteps 10");
    EXPECT_TRUE(g.in_level(103));
    EXPECT_EQ(g.quit(), 0);
}

class DiscSave : public SavedGames, public testing::WithParamInterface<int> {};
TEST_P(DiscSave, LoadsFromTheMenu) {
    const fs::path original = fs::path(std::getenv("IJH_GAME_DIR")) / "SAVE" / saves::slot_name(GetParam());
    if (!fs::exists(original / "SAVE.SAV")) GTEST_SKIP() << "this copy has no saved games";
    const auto game = saved(original);
    Game g(dir, {});
    g.send(std::format("screen page 60000\nwait 500\nkey Escape\nscreen dialog 60000\nwait 500\nkey L\nwait 700\nkey {}\nlevel\nsteps 3", GetParam() + 1));
    ASSERT_TRUE(g.in_level(game.state.level_id));
    ASSERT_TRUE(g.done());
    EXPECT_NEAR(g.get<double>(kHero + 0x0c), game.state.hero()->x, 40);
    EXPECT_NEAR(g.get<double>(kHero + 0x14), game.state.hero()->y, 40);
    EXPECT_EQ(g.get<int16_t>(kHealth), game.state.hero()->locals[9]);
    EXPECT_EQ(g.quit(), 0);
    EXPECT_FALSE(fs::exists(slots));                         // loading writes no saved game
}
INSTANTIATE_TEST_SUITE_P(Slots, DiscSave, testing::Range(0, 6));

TEST_F(SavedGames, AutomaticSavesRotateOverThreeLevelChanges) {
    const auto name = [&](int n) { return saved(slot(n)).name; };
    {
        Game g(dir, {"--level", "101"}, 3);
        g.send("level");
        ASSERT_TRUE(g.wait([&] { return fs::exists(slot(100)); }));
        ASSERT_TRUE(g.walk_out({2820, 2700, 135}, 0, 103));
        ASSERT_TRUE(g.wait([&] { return fs::exists(slot(101)); }));
        ASSERT_TRUE(g.walk_out({2297, 850, 20}, 8, 104));
        ASSERT_TRUE(g.wait([&] { return fs::exists(slot(102)); }));
        EXPECT_EQ(name(100), "Auto 101 South Beach");
        const auto before = read(slot(100) / "SAVE.SAV");
        ASSERT_TRUE(g.walk_out({1525, 1270, 10}, 8, 103));
        ASSERT_TRUE(g.wait([&] { return fs::exists(slot(100) / "00104.LVL"); }));
        EXPECT_NE(read(slot(100) / "SAVE.SAV"), before);
        EXPECT_EQ(g.quit(), 0);
    }
    EXPECT_EQ(name(100), "Auto 103 Ship");
    EXPECT_EQ(name(101), "Auto 103 Ship");
    EXPECT_EQ(name(102), "Auto 104 Back Beach");
    EXPECT_EQ(names(slots), (std::set<std::string>{"00100/00101.LVL", "00100/00104.LVL", "00100/SAVE.SAV", "00101/00101.LVL", "00101/SAVE.SAV", "00102/00101.LVL",
                                                  "00102/00103.LVL", "00102/SAVE.SAV"}));
    EXPECT_FALSE(fs::exists(dir / "save-backups"));
    // What he carries came through the level change before the state was saved.
    EXPECT_EQ(saved(slot(100)).state.globals[161], 41);      // the pistol
    EXPECT_EQ(saved(slot(100)).state.globals[154], 50);      // and its ammunition
    EXPECT_GT(saved(slot(100)).state.hero()->locals[9], 0);

    // From the second page of the load dialog: up from the first slot, Enter, the newest one
    Game g(dir, {}, 3);
    g.send("screen page 60000\nwait 500\nkey Escape\nscreen dialog 60000\nwait 500\nkey L\nwait 700\nkey Up\nwait 150\nkey Return\nwait 400\nkey 1\nlevel\nsteps 10");
    ASSERT_TRUE(g.in_level(103));
    ASSERT_TRUE(g.done());
    EXPECT_EQ(names(slots).size(), 8u);                      // loading is no level change
    EXPECT_EQ(g.quit(), 0);
}

TEST_F(SavedGames, NoAutomaticSaveOfADyingHero) {
    Game g(dir, {"--level", "101"}, 2);
    ASSERT_TRUE(g.wait([&] { if (g.get<uint32_t>(kPictures) == 0) { g.send("key Space 60"); std::this_thread::sleep_for(100ms); return false; } g.set(kHealth, int16_t(0)); return true; }));
    for (int i = 0; i < 100 && g.running(); ++i) { g.set(kHealth, int16_t(0)); std::this_thread::sleep_for(15ms); }
    EXPECT_FALSE(fs::exists(slot(100)));
}

TEST_F(SavedGames, KilledWhileSaving) {
    {
        Game g(dir, {"--level", "101"});
        g.send("level\nsteps 10");
        ASSERT_TRUE(g.in_level(101));
        g.save(0, "a");
        ASSERT_TRUE(g.wait([&] { return fs::exists(slot(0) / "SAVE.SAV"); }));
        EXPECT_EQ(g.quit(), 0);
    }
    const fs::path staging = dir / "saves" / saves::staging_folder;
    // While the program writes, in the middle of the file, when the files are complete, and a little later
    const std::function<bool()> moments[] = {
        [&] { return fs::exists(staging); },
        [&] { std::error_code ec; return fs::file_size(staging / "00000/SAVE.SAV", ec) > 60000 && !ec; },
        [&] { return fs::exists(dir / "save-backups"); },
        [&] { return fs::exists(dir / "save-backups") && !fs::exists(staging / "00000/SAVE.SAV"); }};
    for (const auto& moment : moments) {
        const auto before = contents(slot(0));
        const std::string name = saved(slot(0)).name;
        fs::remove_all(dir / "save-backups");
        {
            Game g(dir, {"--load", "0"});
            g.send("level\nsteps 5");
            ASSERT_TRUE(g.in_level(101));
            g.save(0, "b");
            for (const auto end = std::chrono::steady_clock::now() + 20s; !moment() && std::chrono::steady_clock::now() < end;) {}
            g.kill();
        }
        std::string error;
        EXPECT_TRUE(formats::parse_saved_game(read(slot(0) / "SAVE.SAV"), error)) << error;
        EXPECT_EQ(names(slots), std::set<std::string>{"00000/SAVE.SAV"});
        // Either the old one byte by byte, or the new one with its longer name.
        if (contents(slot(0)) != before) { EXPECT_EQ(saved(slot(0)).name, "b" + name); }
        Game again(dir, {"--load", "0"});
        again.send("level\nsteps 3");
        EXPECT_TRUE(again.in_level(101));
        EXPECT_FALSE(fs::exists(staging));
        EXPECT_EQ(again.quit(), 0);
    }
}

TEST_F(SavedGames, FullDiskKeepsTheOldGame) {
    Game g(dir, {"--level", "101"});
    g.send("level\nsteps 10");
    ASSERT_TRUE(g.in_level(101));
    g.save(0, "a");
    ASSERT_TRUE(g.wait([&] { return fs::exists(slot(0) / "SAVE.SAV"); }));
    const auto old = contents(slots);
    g.limit_files(100000);                                   // less than SAVE.SAV needs
    g.send("steps 5");
    g.save(0, "b");
    g.save(4, "c");
    const auto refusals = [&] {
        const auto log = read(dir / "output.log");
        const std::string text(log.begin(), log.end()), what = "message box: The game could not be saved";
        int n = 0;
        for (size_t at = 0; (at = text.find(what, at)) != text.npos; ++at) ++n;
        return n;
    };
    ASSERT_TRUE(g.wait([&] { return refusals() == 2; }));    // the original ends itself here
    EXPECT_EQ(contents(slots), old);
    g.limit_files(RLIM_INFINITY);
    g.send("steps 5");
    ASSERT_TRUE(g.done());
    EXPECT_FALSE(fs::exists(dir / "saves" / saves::staging_folder));
    g.save(4, "d");
    EXPECT_TRUE(g.wait([&] { return fs::exists(slot(4) / "SAVE.SAV"); }));
    EXPECT_EQ(g.quit(), 0);
}

TEST_F(SavedGames, LoadOptionRefusesWhatCannotBeLoaded) {
    fs::create_directories(slot(3));
    std::ofstream(slot(3) / "SAVE.SAV") << "cut off";
    for (const char* n : {"3", "57"}) {
        Game g(dir, {"--load", n});
        EXPECT_TRUE(g.wait([&] { return !g.running(); })) << n;
    }
    const auto log = read(dir / "output.log");
    EXPECT_NE(std::string(log.begin(), log.end()).find("Saved game 57 cannot be loaded"), std::string::npos);
    // The original ends itself when it lists a damaged one.
    Game g(dir, {});
    g.send("screen page 60000\nwait 500\nkey Escape\nscreen dialog 60000\nwait 500\nkey L\nwait 700\nkey 5\nlevel");
    EXPECT_TRUE(g.in_level(201));
    EXPECT_EQ(g.quit(), 0);
}
} // namespace
