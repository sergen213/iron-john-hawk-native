// The program's drive: the disc below, the player's files above it. The disc is never written to.
#include "reference/win32/fixture.h"
#include "reference/win32/files.h"
#include <sys/stat.h>

using namespace ijh::test;
namespace fs = std::filesystem;
namespace {
constexpr uint32_t kRead = 0x80000000, kWrite = 0x40000000, kBad = 0xffffffff;
enum : uint32_t { CreateNew = 1, CreateAlways, OpenExisting, OpenAlways, TruncateExisting };

class Files : public Win32 {
protected:
    static uint32_t open(std::string_view name, uint32_t access = kRead, uint32_t how = OpenExisting) { return kernel("CreateFileA", {Block(name), access, 0, 0, how, 0x80, 0}); }
    static uint32_t error() { return kernel("GetLastError"); }
    static std::string read(std::string_view name) { // "-" when it cannot be opened
        const uint32_t f = open(name);
        if (f == kBad) return "-";
        const uint32_t size = kernel("GetFileSize", {f, 0});
        const Block to(size + 1), done(4);
        kernel("ReadFile", {f, to, size + 1, done, 0});
        EXPECT_EQ(done.as(), size);
        kernel("CloseHandle", {f});
        return {ptr<char>(to), done.as()};
    }
    static bool write(std::string_view name, std::string_view text, uint32_t how = CreateAlways) {
        const uint32_t f = open(name, kWrite, how);
        if (f == kBad) return false;
        const Block from(text), done(4);
        const bool ok = kernel("WriteFile", {f, from, uint32_t(text.size()), done, 0}) && done.as() == text.size();
        kernel("CloseHandle", {f});
        return ok;
    }
    static std::vector<std::string> list(std::string_view pattern) {
        const Block found(320);
        std::vector<std::string> names;
        const uint32_t h = kernel("FindFirstFileA", {Block(pattern), found});
        if (h == kBad) return names;
        do names.emplace_back(&found.as<char>(44)); while (kernel("FindNextFileA", {h, found}));
        EXPECT_EQ(error(), 18u);
        kernel("FindClose", {h});
        return names;
    }
    static size_t open_files() { return size_t(std::distance(fs::directory_iterator("/proc/self/fd"), {})); }
};
using Names = std::vector<std::string>;
} // namespace

TEST_F(Files, NamesAreFoundAsOnWindows) {
    disc.put("Levels/1Beach/LEVEL.TXT", "beach");
    disc.put("sound/crate.wav", "crash");
    disc.put("Größe.txt", "ü");
    on_guest([] {
        for (const char* name : {"LEVELS\\1BEACH\\LEVEL.TXT", "levels/1beach/level.txt", ".\\Levels\\.\\1beach\\level.txt", "levels\\2cliff\\..\\1beach\\level.txt",
                                 "C:\\IronJohn\\levels\\1beach\\level.txt", "c:\\ironjohn\\\\levels\\1beach\\level.txt", "D:\\levels\\1beach\\level.txt", "levels\\1beach\\level.txt   ", "levels\\1beach\\level.txt."})
            EXPECT_EQ(read(name), "beach") << name;
        EXPECT_EQ(read("sound\\crate.wav   "), "crash");              // the scripts write names like this
        EXPECT_EQ(read("GR\xf6\xdf" "E.TXT"), "ü");                   // code page 1252
        for (const char* name : {"C:\\levels\\1beach\\level.txt", "E:\\x", "..\\x", "levels\\..\\..\\x", "\\levels", "C:\\IronJohnny\\x", ""}) {
            EXPECT_EQ(open(name), kBad) << name;
            EXPECT_EQ(error(), 3u) << name;
        }
        EXPECT_EQ(open("levels\\none.txt"), kBad); EXPECT_EQ(error(), 2u);
        EXPECT_EQ(open("levels"), kBad); EXPECT_EQ(error(), 5u);      // a folder
    });
}
TEST_F(Files, CurrentFolderMoves) {
    disc.put("Levels/1Beach/LEVEL.TXT", "beach");
    on_guest([] {
        ASSERT_TRUE(kernel("SetCurrentDirectoryA", {Block("levels\\1BEACH")}));
        EXPECT_EQ(read("level.txt"), "beach"); EXPECT_EQ(read("..\\1beach\\level.txt"), "beach");
        const Block out(300);
        const uint32_t n = kernel("GetCurrentDirectoryA", {300, out});
        EXPECT_EQ(n, std::strlen(&out.as<char>()));
        EXPECT_STRCASEEQ(&out.as<char>(), "C:\\IronJohn\\levels\\1beach");
        EXPECT_EQ(kernel("GetCurrentDirectoryA", {4, out}), n + 1);
        EXPECT_FALSE(kernel("SetCurrentDirectoryA", {Block("nowhere")}));
        EXPECT_EQ(list(".").size(), 1u);                              // how the program tests for a folder (0x4072ec)
        EXPECT_TRUE(kernel("SetCurrentDirectoryA", {Block("C:\\IronJohn")}));
        EXPECT_EQ(list(".").size(), 1u);
    });
}
TEST_F(Files, TheDiscIsNeverChanged) {
    disc.put("Data/a.txt", "old a"); disc.put("Data/b.txt", "old b"); disc.put("Data/c.txt", "old c");
    on_guest([] {
        EXPECT_TRUE(write("data\\a.txt", "new"));
        EXPECT_EQ(read("DATA\\A.TXT"), "new");
        EXPECT_TRUE(write("data\\b.txt", "NEW", OpenExisting));       // changes the beginning of a copy
        EXPECT_EQ(read("data\\b.txt"), "NEW b");
        EXPECT_FALSE(kernel("DeleteFileA", {Block("data\\c.txt")})); EXPECT_EQ(error(), 5u);
        EXPECT_FALSE(kernel("MoveFileA", {Block("data\\c.txt"), Block("data\\d.txt")}));
        EXPECT_TRUE(kernel("CopyFileA", {Block("data\\c.txt"), Block("data\\e.txt"), 1}));
        EXPECT_FALSE(kernel("CopyFileA", {Block("data\\c.txt"), Block("data\\e.txt"), 1}));
        EXPECT_FALSE(write("data\\c.txt", "x", CreateNew)); EXPECT_EQ(error(), 80u);
        EXPECT_FALSE(write("data\\none.txt", "x", OpenExisting)); EXPECT_FALSE(write("none\\x.txt", "x"));
        EXPECT_EQ(list("data\\*.txt"), (Names{"a.txt", "b.txt", "c.txt", "e.txt"}));
        EXPECT_TRUE(kernel("DeleteFileA", {Block("data\\a.txt")}));
        EXPECT_EQ(read("data\\a.txt"), "old a");                      // the disc's shows again
    });
    EXPECT_EQ(contents(disc / "Data/a.txt"), "old a"); EXPECT_EQ(contents(disc / "Data/b.txt"), "old b"); EXPECT_EQ(contents(disc / "Data/c.txt"), "old c");
    EXPECT_EQ(std::distance(fs::directory_iterator(disc / "Data"), {}), 3);
    EXPECT_EQ(std::distance(fs::directory_iterator(saves.path()), {}), 1) << "one folder, whatever the spelling";
}
// Mixed file by file, a new game would continue with levels of the disc's saved game.
TEST_F(Files, OwnSaveSlotHidesTheDiscs) {
    for (const char* slot : {"00000", "00001"}) for (const char* file : {"SAVE.SAV", "BEACH.LVL", "CLIFF.LVL"}) disc.put(std::format("SAVE/{}/{}", slot, file), "disc");
    saves.put("Save/00000/SAVE.SAV", "mine");
    on_guest([] {
        EXPECT_EQ(read("SAVE\\00000\\SAVE.SAV"), "mine");
        EXPECT_EQ(read("SAVE\\00000\\CLIFF.LVL"), "-");
        EXPECT_EQ(kernel("GetFileAttributesA", {Block("save\\00000\\cliff.lvl")}), ~0u);
        EXPECT_EQ(list("SAVE\\00000\\*.LVL"), Names{}); EXPECT_EQ(list("SAVE\\00000\\*.SAV"), Names{"SAVE.SAV"});
        EXPECT_EQ(read("SAVE\\00001\\SAVE.SAV"), "disc"); EXPECT_EQ(list("SAVE\\00001\\*.LVL").size(), 2u);
        EXPECT_EQ(list("SAVE\\0*"), (Names{"00000", "00001"}));
        // The first file of a new slot takes the whole slot.
        ASSERT_TRUE(kernel("CreateDirectoryA", {Block("SAVE\\00002")}));
        EXPECT_FALSE(kernel("CreateDirectoryA", {Block("SAVE\\00001")})); EXPECT_EQ(error(), 183u);
        ASSERT_TRUE(write("SAVE\\00001\\SAVE.SAV", "mine too"));
        EXPECT_EQ(read("SAVE\\00001\\BEACH.LVL"), "-");
    });
    EXPECT_EQ(contents(disc / "SAVE/00001/SAVE.SAV"), "disc");
}
TEST_F(Files, SeekTruncateAndSizes) {
    on_guest([] {
        const uint32_t f = open("x.bin", kRead | kWrite, CreateAlways);
        ASSERT_NE(f, kBad);
        const Block text("0123456789"), done(4), high(4);
        kernel("WriteFile", {f, text, 10, done, 0});
        EXPECT_EQ(kernel("SetFilePointer", {f, uint32_t(-3), 0, 2}), 7u);
        const Block two(4);
        kernel("ReadFile", {f, two, 2, done, 0});
        EXPECT_EQ(std::string_view(&two.as<char>(), 2), "78");
        EXPECT_EQ(kernel("SetFilePointer", {f, uint32_t(-4), 0, 1}), 5u);
        EXPECT_TRUE(kernel("SetEndOfFile", {f}));
        EXPECT_EQ(kernel("GetFileSize", {f, high}), 5u); EXPECT_EQ(high.as(), 0u);
        EXPECT_EQ(kernel("SetFilePointer", {f, uint32_t(-1), 0, 0}), kBad); EXPECT_EQ(error(), 131u);
        kernel("ReadFile", {f, two, 2, done, 0}); EXPECT_EQ(done.as(), 0u); // at the end
        kernel("CloseHandle", {f});
        EXPECT_FALSE(kernel("ReadFile", {f, two, 2, done, 0})); EXPECT_EQ(error(), 6u);
        EXPECT_FALSE(kernel("CloseHandle", {f}));
    });
}
TEST_F(Files, FullDiskIsReported) {
    fs::create_symlink("/dev/full", saves / "full.txt");
    on_guest([] {
        const uint32_t f = open("full.txt", kWrite, OpenExisting);
        ASSERT_NE(f, kBad);
        const Block text("data"), done(4);
        done.as() = 99;
        EXPECT_FALSE(kernel("WriteFile", {f, text, 4, done, 0}));
        EXPECT_EQ(error(), 112u); EXPECT_EQ(done.as(), 0u);
        kernel("CloseHandle", {f});
    });
}
TEST_F(Files, ReadOnlySaveFolderIsReported) {
    if (::geteuid() == 0) GTEST_SKIP() << "root may write everywhere";
    ::chmod(saves.path().c_str(), 0555);
    on_guest([] { EXPECT_FALSE(write("x.txt", "x")); EXPECT_EQ(error(), 5u); });
    ::chmod(saves.path().c_str(), 0755);
}
TEST_F(Files, NoHandleStaysOpen) {
    disc.put("a/b.txt", "b");
    on_guest([] {
        const auto work = [] { read("a\\b.txt"); read("none"); write("a\\c.txt", "c"); write("SAVE.TMP", "x"); list("a\\*"); list("none\\*"); };
        work();
        const size_t before = open_files();
        const uint32_t handle = handles().add(new EventObject(true, true));
        handles().close(handle);
        for (int i = 0; i < 200; ++i) work();
        EXPECT_EQ(open_files(), before);
        const uint32_t after = handles().add(new EventObject(true, true));
        handles().close(after);
        EXPECT_EQ(after, handle);
    });
}
TEST_F(Files, FindDataHasTheLayoutOfWindows) {
    disc.put("a.txt", "12345");
    on_guest([] {
        const Block found(320);
        std::memset(ptr(found), 0xee, 320);
        const uint32_t h = kernel("FindFirstFileA", {Block("a.txt"), found});
        ASSERT_NE(h, kBad);
        EXPECT_EQ(found.as(0), 0x20u); EXPECT_EQ(found.as(7), 0u); EXPECT_EQ(found.as(8), 5u);
        EXPECT_STREQ(&found.as<char>(44), "a.txt");
        EXPECT_EQ(found.as<uint8_t>(318), 0xee);
        const Block local(8), back(8), dos(4);
        kernel("FileTimeToLocalFileTime", {found + 20, local}); kernel("LocalFileTimeToFileTime", {local, back});
        EXPECT_EQ(std::memcmp(ptr(back), ptr(found + 20), 8), 0);
        EXPECT_TRUE(kernel("FileTimeToDosDateTime", {local, dos, dos + 2}));
        EXPECT_GE(dos.as<uint16_t>() >> 9, 2020 - 1980);
        kernel("FindClose", {h});
    });
}
