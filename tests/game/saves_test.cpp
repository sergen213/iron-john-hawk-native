// The file part of src/game/saves.h, with made-up saved games.
#include "formats/builders.h"
#include "game/saves.h"
#include <csignal>
#include <fstream>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace ijh::game;
namespace {
void write(const fs::path& file, const std::string& data) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << data;
}
std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
std::string saved_game() { const auto d = build::saved_game(); return {d.begin(), d.end()}; }

class Saves : public testing::Test {
protected:
    void SetUp() override {
        std::string name = (fs::temp_directory_path() / "ijh-saves-XXXXXX").string();
        ASSERT_TRUE(mkdtemp(name.data()));
        dir = name;
        root = dir / "saves/SAVE";
        staging = dir / "saves" / saves::staging_folder;
        backups = dir / "save-backups";
        fs::create_directories(root);
    }
    void TearDown() override { fs::remove_all(dir); }
    // Every file of one generation holds the same text.
    static void generation(const fs::path& slot, int n) { for (const char* f : {"SAVE.SAV", "00101.LVL", "00102.LVL"}) write(slot / f, std::to_string(n)); }
    static std::string whole(const fs::path& slot) { // the generation, or "" for a mixture
        const std::string a = read(slot / "SAVE.SAV");
        return a == read(slot / "00101.LVL") && a == read(slot / "00102.LVL") ? a : "";
    }
    std::vector<std::string> names(const fs::path& folder) {
        std::vector<std::string> out;
        for (const auto& e : fs::directory_iterator(folder)) out.push_back(e.path().filename());
        std::ranges::sort(out);
        return out;
    }
    fs::path dir, root, staging, backups;
};

TEST_F(Saves, NewFolderReplacesTheWholeOldSlot) {
    generation(root / "00002", 1);
    write(root / "00002/00301.LVL", "of an older game");
    generation(staging / "00002", 2);
    std::string error;
    ASSERT_TRUE(saves::replace_slot(staging / "00002", root / "00002", error)) << error;
    EXPECT_EQ(whole(root / "00002"), "2");
    EXPECT_FALSE(fs::exists(root / "00002/00301.LVL"));
    EXPECT_FALSE(fs::exists(staging / "00002"));
}

TEST_F(Saves, FirstSaveNeedsNoFolder) {
    fs::remove(root);
    generation(staging / "00000", 1);
    std::string error;
    ASSERT_TRUE(saves::replace_slot(staging / "00000", root / "00000", error)) << error;
    EXPECT_EQ(whole(root / "00000"), "1");
}

// SIGKILL at any moment, many times: after recover() the slot is one of the two complete games.
TEST_F(Saves, KilledProcessLeavesACompleteSlot) {
    generation(root / "00001", 0);
    for (int run = 0; run < 40; ++run) {
        const pid_t child = fork();
        if (child == 0) {
            std::string error;
            for (int n = 1;; ++n) { generation(staging / "00001", n); if (!saves::replace_slot(staging / "00001", root / "00001", error)) _exit(1); }
        }
        ASSERT_GT(child, 0);
        usleep(useconds_t(3000 + run * 379));
        kill(child, SIGKILL);
        int status = 0;
        waitpid(child, &status, 0);
        ASSERT_TRUE(WIFSIGNALED(status)) << "the child failed by itself";
        saves::recover(dir / "saves");
        ASSERT_NE(whole(root / "00001"), "") << "run " << run;
        ASSERT_FALSE(fs::exists(staging));
    }
}

TEST_F(Saves, RecoverRestoresASlotThatWasMovedAway) { // file systems without exchange, killed between the two renames
    generation(staging / "old/00003", 1);
    generation(staging / "old/00004", 1);
    generation(root / "00004", 2);
    saves::recover(dir / "saves");
    EXPECT_EQ(whole(root / "00003"), "1");
    EXPECT_EQ(whole(root / "00004"), "2");
    EXPECT_FALSE(fs::exists(staging));
}

TEST_F(Saves, FailedReplacementKeepsTheOldSlot) {
    if (geteuid() == 0) GTEST_SKIP() << "root ignores permissions";
    generation(root / "00001", 1);
    generation(staging / "00001", 2);
    chmod(root.c_str(), 0555);
    std::string error;
    EXPECT_FALSE(saves::replace_slot(staging / "00001", root / "00001", error));
    chmod(root.c_str(), 0755);
    EXPECT_NE(error, "");
    EXPECT_EQ(whole(root / "00001"), "1");
}

TEST_F(Saves, BackupHoldsThePlayersSlotsInTheLaunchersLayout) {
    generation(root / "00000", 1);
    generation(root / "00005", 2);
    generation(root / "00100", 3);                           // automatic
    fs::create_directories(root / "00003");                  // a leftover
    write(backups / "20200101-000000/SAVE/00000/SAVE.SAV", "made by hand");
    std::string error;
    ASSERT_TRUE(saves::back_up(root, backups, error)) << error;
    const auto made = names(backups);
    ASSERT_EQ(made.size(), 2u);
    EXPECT_TRUE(made[1].ends_with("-save-auto")) << made[1];
    EXPECT_EQ(names(backups / made[1] / "SAVE"), (std::vector<std::string>{"00000", "00005"}));
    // The next save must not reach into the backup.
    generation(staging / "00000", 9);
    ASSERT_TRUE(saves::replace_slot(staging / "00000", root / "00000", error)) << error;
    EXPECT_EQ(whole(backups / made[1] / "SAVE/00000"), "1");
}

TEST_F(Saves, OnlyTheNewestBackupsOfTheGameStay) {
    write(backups / "20200101-000000/SAVE/00000/SAVE.SAV", "made by hand");
    write(backups / "20200101-000001-auto/SAVE/00000/SAVE.SAV", "made by the launcher");
    std::string error;
    const int count = int(saves::kept_backups) + 5;
    for (int n = 1; n <= count; ++n) { // several in the same second
        generation(staging / "00000", n);
        ASSERT_TRUE(saves::replace_slot(staging / "00000", root / "00000", error)) << error;
        ASSERT_TRUE(saves::back_up(root, backups, error)) << error;
    }
    std::vector<int> kept;
    for (const auto& name : names(backups)) if (name.ends_with("-save-auto")) kept.push_back(std::stoi(whole(backups / name / "SAVE/00000")));
    std::ranges::sort(kept);
    ASSERT_EQ(kept.size(), saves::kept_backups);
    EXPECT_EQ(kept.front(), 6);
    EXPECT_EQ(kept.back(), count);
    EXPECT_EQ(names(backups).size(), saves::kept_backups + 2);
}

TEST_F(Saves, AutomaticSavesRotate) {
    const auto put = [&](int slot, int age) {
        write(root / saves::slot_name(slot) / "SAVE.SAV", "x");
        fs::last_write_time(root / saves::slot_name(slot) / "SAVE.SAV", fs::file_time_type::clock::now() - std::chrono::minutes(age));
    };
    EXPECT_EQ(saves::next_automatic(saves::automatic_slots(root), 3), 100);
    put(5, 0); put(99, 0); put(120, 0);                      // none of these is automatic
    put(100, 30); put(101, 20);
    EXPECT_EQ(saves::next_automatic(saves::automatic_slots(root), 3), 102);
    put(102, 10);
    EXPECT_EQ(saves::next_automatic(saves::automatic_slots(root), 3), 100);
    put(100, 5);
    EXPECT_EQ(saves::next_automatic(saves::automatic_slots(root), 3), 101);
    EXPECT_EQ(saves::automatic_slots(root), (std::vector<int>{100, 102, 101}));
    EXPECT_EQ(saves::next_automatic(saves::automatic_slots(root), 2), 102); // 101 goes as well
}

TEST_F(Saves, IncompleteSlotsAreFound) {
    const fs::path levels = dir / "saves/IJDATA", slot = staging / "00000";
    write(levels / "00101.LVL", "0123456789");
    write(levels / "BEACH.GOB", "not part of a saved game");
    write(slot / "SAVE.SAV", saved_game());
    EXPECT_NE(saves::find_damage(slot, levels), "");
    write(slot / "00101.LVL", "01234");
    EXPECT_NE(saves::find_damage(slot, levels), "");
    write(slot / "00101.LVL", "0123456789");
    EXPECT_EQ(saves::find_damage(slot, levels), "");
    write(slot / "SAVE.SAV", saved_game().substr(0, saved_game().size() - 1));
    EXPECT_NE(saves::find_damage(slot, levels), "");
    write(slot / "SAVE.SAV", "");                            // what a full disk leaves
    EXPECT_NE(saves::find_damage(slot, levels), "");
}

TEST(SaveNames, FitTheProgram) {
    for (const int level : {101, 102, 103, 104, 201, 301, 302, 303, 304, 401, 402, 403, 501, 502, 601, 602, 603, 604, 701, 801, 802, 803, 999}) {
        const std::string name = saves::automatic_name(level);
        EXPECT_TRUE(name.starts_with("Auto " + std::to_string(level))) << name;
        EXPECT_LT(name.size(), 80u);
    }
    EXPECT_EQ(saves::automatic_name(101), "Auto 101 South Beach");
}
} // namespace
