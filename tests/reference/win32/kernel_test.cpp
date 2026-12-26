#include "reference/win32/fixture.h"
#include "support/smacker_film.h"
#include "audio/mixer.h"
#include <atomic>
#include <chrono>

using namespace ijh::test;
namespace {
class Kernel : public Win32 {
protected:
    static std::string profile(const char* section, const char* key, const char* file = "Iron.ini", uint32_t room = 200) {
        const Block out(room + 1);
        out.as<char>(room) = 'x';
        const uint32_t n = kernel("GetPrivateProfileStringA", {Block(section), Block(key), Block("none"), out, room, Block(file)});
        EXPECT_EQ(out.as<char>(room), 'x');
        EXPECT_EQ(n, std::strlen(&out.as<char>()));
        return &out.as<char>();
    }
    static bool set(const char* section, const char* key, const char* value) { return kernel("WritePrivateProfileStringA", {Block(section), Block(key), Block(value), Block("Iron.ini")}); }
};
} // namespace

TEST_F(Kernel, SettingsFileKeepsWhatItDoesNotKnow) {
    disc.put("IRON.INI", "; of the disc\r\n[Paths]\r\nCDPath = \"D:\\\"\r\n\r\n[Options]\r\nVolume=5\r\n;Volume=9\r\n");
    on_guest([] {
        EXPECT_EQ(profile("paths", "cdpath"), "D:\\");
        EXPECT_EQ(profile("Options", "Volume"), "5"); EXPECT_EQ(profile("Options", "Nothing"), "none"); EXPECT_EQ(profile("Nothing", "Volume"), "none");
        EXPECT_EQ(profile("Options", "Volume", "C:\\WINDOWS\\iron.ini"), "5");
        EXPECT_EQ(profile("Paths", "CDPath", "Iron.ini", 3), "D:");   // cut to the room there is
        EXPECT_EQ(kernel("GetPrivateProfileIntA", {Block("Options"), Block("volume"), 7, Block("Iron.ini")}), 5u);
        EXPECT_EQ(kernel("GetPrivateProfileIntA", {Block("Options"), Block("none"), 7, Block("Iron.ini")}), 7u);
        EXPECT_TRUE(set("Options", "Volume", "6")); EXPECT_TRUE(set("Options", "Speed", "2")); EXPECT_TRUE(set("New", "a", "b"));
        EXPECT_EQ(profile("Options", "Volume"), "6");
        // Also from another folder: the program names the file without a path.
        kernel("SetCurrentDirectoryA", {Block("C:\\IronJohn\\.")});
        EXPECT_EQ(profile("New", "A"), "b");
    });
    EXPECT_EQ(contents(saves / "Iron.ini").substr(0, 13), "; of the disc");
    std::string all = contents(saves / "Iron.ini");
    EXPECT_NE(all.find("Volume=6\r\n;Volume=9\r\nSpeed=2\r\n[New]\r\na=b\r\n"), all.npos) << all;
    EXPECT_NE(contents(disc / "IRON.INI").find("Volume=5"), std::string::npos);
}
TEST_F(Kernel, StackAndPagesCanBeAsked) { // the C library looks for the bounds of its stack this way (0x439777)
    on_guest([] {
        const Block info(28);
        const Bounds b = stack_bounds();
        ASSERT_EQ(kernel("VirtualQuery", {b.high - 100, info, 28}), 28u);
        EXPECT_EQ(info.as(0), (b.high - 100) & ~0xfffu); EXPECT_EQ(info.as(1), b.low); EXPECT_EQ(info.as(0) + info.as(3), b.high);
        EXPECT_EQ(kernel("VirtualQuery", {b.low, info, 27}), 0u);
        const addr a = kernel("VirtualAlloc", {0, 0x25000, 0x3000, 4});
        ASSERT_NE(a, 0u);
        kernel("VirtualQuery", {a + 0x24fff, info, 28});
        EXPECT_EQ(info.as(1), a); EXPECT_EQ(info.as(3), 0x1000u);
        EXPECT_FALSE(kernel("VirtualFree", {a + 0x1000, 0, 0x8000}));
        EXPECT_TRUE(kernel("VirtualFree", {a, 0, 0x8000})); EXPECT_FALSE(kernel("VirtualFree", {a, 0, 0x8000}));
    });
}
TEST_F(Kernel, SemaphoresThroughHandles) {
    on_guest([] {
        const uint32_t s = kernel("CreateSemaphoreA", {0, 1, 2, 0});
        const Block before(4);
        EXPECT_TRUE(kernel("ReleaseSemaphore", {s, 1, before})); EXPECT_EQ(before.as(), 1u);
        EXPECT_FALSE(kernel("ReleaseSemaphore", {s, 1, before})); EXPECT_EQ(kernel("GetLastError"), 298u);
        EXPECT_EQ(kernel("WaitForSingleObject", {s, 0}), 0u); EXPECT_EQ(kernel("WaitForSingleObject", {s, 0}), 0u);
        EXPECT_EQ(kernel("WaitForSingleObject", {s, 1}), kWaitTimeout);
        kernel("CloseHandle", {s});
        EXPECT_FALSE(kernel("ReleaseSemaphore", {s, 1, 0})); EXPECT_EQ(kernel("GetLastError"), 6u);
    });
}
TEST_F(Kernel, CriticalSectionKeepsOthersOut) {
    static addr section;
    static int count, inside;
    static std::atomic<int> clashes;
    count = inside = 0; clashes = 0;
    section = alloc(24);
    on_guest([] { kernel("InitializeCriticalSection", {section}); });
    const std::function<void()> work = [] {
        for (int i = 0; i < 2000; ++i) {
            kernel("EnterCriticalSection", {section}); kernel("EnterCriticalSection", {section});
            clashes += inside++;
            ++count;
            --inside;
            kernel("LeaveCriticalSection", {section}); kernel("LeaveCriticalSection", {section});
        }
    };
    std::vector<uint32_t> threads;
    for (int i = 0; i < 4; ++i) threads.push_back(start_on_guest(work));
    for (const uint32_t t : threads) exit_code_of(t);
    EXPECT_EQ(count, 8000); EXPECT_EQ(clashes, 0);
    guest::free(section);
}
TEST_F(Kernel, CommandLineAndDisk) {
    on_guest([] {
        EXPECT_STREQ(ptr<char>(kernel("GetCommandLineA")), "\"C:\\IronJohn\\ijwin.exe\" LEVEL.TXT");
        const Block v(16);
        kernel("GetDiskFreeSpaceA", {0, v, v + 4, v + 8, v + 12});
        EXPECT_GT(int32_t(v.as(0) * v.as(1) * v.as(2)), 0); EXPECT_GT(int32_t(v.as(0) * v.as(1)), 0); // the program counts with signs
    });
}

// ---- films, through the functions of smackw32 -----------------------------------------------------------------------
TEST_F(Kernel, FilmIsPaintedBetweenTheCallersBytes) {
    SmackerFilm film;
    film.speed = 5;
    film.sound = true;
    constexpr SmackerFilm::Palette palette{{{0, 0, 0}, {63, 0, 0}, {0, 63, 0}, {10, 20, 30}}};
    film.add(SmackerFilm::One, palette).sound.assign(220, 16384);
    film.add(SmackerFilm::Two).sound.assign(220, 16384);
    disc.put("VIDEOS/A.SMK", film.bytes());
    on_guest([] {
        const auto smack = [](std::string_view name, std::initializer_list<uint32_t> args) { return import("smackw32", std::format("_{}@{}", name, args.size() * 4), args); };
        EXPECT_EQ(smack("SmackOpen", {Block("videos\\none.smk"), 0, ~0u}), 0u);
        const addr s = smack("SmackOpen", {Block("videos\\a.smk"), 0xfe000, ~0u});
        ASSERT_NE(s, 0u);
        EXPECT_TRUE(ijh::host::film_playing());
        const uint32_t* head = ptr<uint32_t>(s);
        EXPECT_EQ(head[1], 32u); EXPECT_EQ(head[2], 16u); EXPECT_EQ(head[3], 2u); EXPECT_EQ(head[4], 5u);
        EXPECT_EQ(ref<uint32_t>(s + 0x68), 1u); EXPECT_EQ(ref<uint8_t>(s + 0x6c + 3), 255); // new palette, red of entry 1
        constexpr uint32_t pitch = 40, lines = 14;                    // fewer lines than the film has
        const Block buffer(pitch * lines + 64);
        std::memset(ptr(buffer), 0xee, pitch * lines + 64);
        smack("SmackToBuffer", {s, 5, 2, pitch, lines, buffer, 0});
        smack("SmackDoFrame", {s});
        for (uint32_t y = 0; y < lines + 1; ++y) for (uint32_t x = 0; x < pitch; ++x)
            ASSERT_EQ(buffer.as<uint8_t>(y * pitch + x), y >= 2 && y < lines && x >= 5 && x < 37 ? 1 : 0xee) << x << "," << y;
        std::array<float, 64> sound;
        ijh::host::mixer().mix(sound.data(), 32); EXPECT_NEAR(sound[62], 0.5f, 0.02);
        smack("SmackVolumePan", {s, 0xfe000, 16384, 32768});
        ijh::host::mixer().mix(sound.data(), 32); EXPECT_NEAR(sound[62], 0.25f, 0.02);
        smack("SmackNextFrame", {s});
        EXPECT_EQ(ref<uint32_t>(s + 0x68), 0u);
        for (uint32_t ms = 0; smack("SmackWait", {s}) && ms < kPatience; ++ms) {}
        smack("SmackDoFrame", {s});
        EXPECT_EQ(buffer.as<uint8_t>(2 * pitch + 5), 2);
        smack("SmackClose", {s});
        EXPECT_FALSE(ijh::host::film_playing());
        ijh::host::mixer().mix(sound.data(), 32); EXPECT_EQ(sound[62], 0);
        // A film that is wider than the room the program made for it.
        const addr wide = smack("SmackOpen", {Block("videos\\a.smk"), 0, ~0u});
        std::memset(ptr(buffer), 0xee, pitch * lines + 64);
        smack("SmackToBuffer", {wide, 20, 0, pitch, lines, buffer, 0});
        smack("SmackDoFrame", {wide});
        EXPECT_EQ(buffer.as<uint8_t>(39), 1); EXPECT_EQ(buffer.as<uint8_t>(pitch), 0xee); EXPECT_EQ(buffer.as<uint8_t>(pitch * lines), 0xee);
        smack("SmackClose", {wide});
    });
}
