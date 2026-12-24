// The smaller parts around the program: its settings file, the width of the view, the window layout, and test scripts.
#include "app/backdrop.h"
#include "app/frame_store.h"
#include "app/layout.h"
#include "app/script.h"
#include "formats/png.h"
#include "game/game.h"
#include "support/folder.h"
#include <cstring>
#include <gtest/gtest.h>
#include <thread>

using namespace ijh;

TEST(Configuration, KeepsWhatTheProgramWrote) {
    const test::Folder folder;
    game::write_configuration(folder, {});
    IniFile ini;
    ASSERT_TRUE(ini.load(folder / "IronJohn.INI"));
    EXPECT_EQ(ini.get("Paths.CDDPath"), "D:\\");
    EXPECT_TRUE(std::filesystem::exists(folder / "IRONJOHN.ICO"));
    folder.put("IronJohn.INI", "[Paths]\nCDDPath=E:\\\n[Options]\nSoundVolume=77\nMaxDiskUsed=200\n[Other]\na=b\n");
    folder.put("IRONJOHN.ICO", "icon");
    game::write_configuration(folder, {});
    IniFile again;
    ASSERT_TRUE(again.load(folder / "IronJohn.INI"));
    EXPECT_EQ(again.get("Paths.CDDPath"), "D:\\"); EXPECT_EQ(again.get("Options.SoundVolume"), "77"); EXPECT_EQ(again.get("Options.MaxDiskUsed"), "0"); EXPECT_EQ(again.get("Other.a"), "b");
    EXPECT_EQ(test::contents(folder / "IRONJOHN.ICO"), "icon");
}
TEST(View, WidthFollowsTheWindow) {
    using game::view_width;
    EXPECT_EQ(view_width(Aspect::Original, 3840, 1080), 640);
    EXPECT_EQ(view_width(Aspect::Wide16x9, 0, 0), 712); EXPECT_EQ(view_width(Aspect::Wide21x9, 0, 0), 952); EXPECT_EQ(view_width(Aspect::Wide32x9, 0, 0), 1424);
    EXPECT_EQ(view_width(Aspect::Auto, 1280, 800), 640); EXPECT_EQ(view_width(Aspect::Auto, 1920, 1080), 712); EXPECT_EQ(view_width(Aspect::Auto, 5120, 1440), 1424);
    EXPECT_EQ(view_width(Aspect::Auto, 800, 600), 640);               // never less than the original
    EXPECT_EQ(view_width(Aspect::Auto, 10000, 100), 1424);
    EXPECT_EQ(view_width(Aspect::Auto, 0, 0), 640);
    for (int w = 300; w < 6000; w += 7) EXPECT_EQ(view_width(Aspect::Auto, w, 900) % 8, 0);
}
TEST(View, LevelNumbers) {
    EXPECT_EQ(game::level_file(101), "LEVELS\\1BEACH\\BEACH\\LEVEL.TXT");
    EXPECT_EQ(game::level_file(803), "LEVELS\\8KEEP\\EBEACH\\LEVEL.TXT");
    for (const int none : {0, -1, 100, 105, 804}) EXPECT_EQ(game::level_file(none), "");
}
TEST(Layout, PictureIsCentredAndMapsBothWays) {
    using app::Layout;
    for (const bool whole : {false, true}) for (const auto& [w, h, view] : {std::tuple{1920, 1080, 712}, {1280, 800, 640}, {3440, 1440, 952}, {500, 900, 640}}) {
        const Layout l = Layout::fit(w, h, 0, view, 400, whole);
        EXPECT_GE(l.x, 0); EXPECT_GE(l.y, 0);
        EXPECT_NEAR(l.x * 2 + view * l.scale, w, 1.01); EXPECT_NEAR(l.y * 2 + 400 * l.scale, h, 1.01);
        EXPECT_TRUE(!whole || l.scale < 1 || l.scale == std::floor(l.scale));
        for (const double x : {0.0, 17.0, 639.5}) { EXPECT_NEAR(l.guest_x(l.window_x(x)), x, 1e-9); EXPECT_NEAR(l.guest_y(l.window_y(x)), x, 1e-9); }
    }
}
TEST(Layout, AFillingPageLeavesNoBarsButOnTheRight) {
    using app::Layout;
    for (const auto& [w, h] : {std::pair{2560, 1440}, {1280, 800}, {3440, 1440}, {5120, 1440}, {1024, 768}, {1280, 1024}}) {
        const Layout l = Layout::fill(w, h, 640, 400);
        EXPECT_EQ(l.x, 0); EXPECT_EQ(l.y, 0);
        EXPECT_NEAR(l.scale_y * 400, h, 1e-9); EXPECT_LE(l.scale * 640, w + 1e-9);
        EXPECT_LE(l.scale_y, l.scale * 1.2801);
        EXPECT_NEAR(l.guest_y(l.window_y(367)), 367, 1e-9); EXPECT_NEAR(l.guest_x(l.window_x(460)), 460, 1e-9);
    }
    const Layout high = Layout::fill(500, 900, 640, 400);             // stretching it so far would spoil it
    EXPECT_EQ(high.scale_y, high.scale); EXPECT_GT(high.y, 0);
}
TEST(ContinuesRight, NeedsAPlainRightEdgeOnly) {
    app::Picture p{.width = 712, .height = 400};
    p.pixels.assign(712 * 400 * 2, 0);
    const auto put = [&](int x, int y, uint16_t v) { std::memcpy(&p.pixels[size_t(y * 712 + x) * 2], &v, 2); };
    EXPECT_FALSE(app::continues_right(p, 640));                       // all black: nothing to continue
    for (int y = 0; y < 400; ++y) for (int x = 0; x < 640; ++x) put(x, y, x < 300 ? uint16_t(x * 977 + y * 31) : uint16_t((y / 40) << 11 | (y / 60))); // a gradient downwards
    EXPECT_TRUE(app::continues_right(p, 640));
    for (int y = 0; y < 400; ++y) put(645, y, 0xffff);                // what is left beside the page does not matter
    EXPECT_TRUE(app::continues_right(p, 640));
    p.film = true; EXPECT_FALSE(app::continues_right(p, 640)); p.film = false;
    put(630, 200, 0xffff);
    EXPECT_FALSE(app::continues_right(p, 640));
    put(630, 200, uint16_t(5 << 11 | 3)); EXPECT_TRUE(app::continues_right(p, 640));
    for (int y = 200; y < 400; ++y) for (int x = 600; x < 640; ++x) put(x, y, 0xffff); // an edge across
    EXPECT_FALSE(app::continues_right(p, 640));
}
TEST(PageWidth, OnlyLevelsAndFilmsAreWide) {
    app::Picture p{.width = 712, .height = 400};
    std::vector<uint16_t> level;
    const auto put = [&](int x0, int x1, uint16_t v) { for (int y = 0; y < 400; ++y) for (int x = x0; x < x1; ++x) std::memcpy(&p.pixels[size_t(y * 712 + x) * 2], &v, 2); };
    p.pixels.assign(712 * 400 * 2, 0);
    put(0, 640, 7);
    EXPECT_EQ(app::page_width(p, level), 640);                        // black beside the page
    put(640, 656, 99);
    EXPECT_EQ(app::page_width(p, level), 640);                        // the end of the opening film beside the main menu
    p.film = true; EXPECT_EQ(app::page_width(p, level), 712); p.film = false;
    level.assign(712 * 400, 5);
    EXPECT_EQ(app::page_width(p, level), 640);
    put(0, 712, 5); put(100, 300, 8);
    EXPECT_EQ(app::page_width(p, level), 712);                        // a small window over the level
    put(0, 640, 8);
    EXPECT_EQ(app::page_width(p, level), 640);                        // the inventory, and what is left of the level
    app::Picture narrow{.width = 640, .height = 400};
    EXPECT_EQ(app::page_width(narrow, level), 640);
}
TEST(Backdrop, ContinuesThePageAndGetsDarker) {
    std::vector<uint16_t> page(640 * 400);
    for (int y = 0; y < 400; ++y) for (int x = 0; x < 640; ++x) page[size_t(y * 640 + x)] = x < 320 ? 0xf800 : 0x001f; // red, blue
    const auto b = app::make_backdrop(page.data(), 640, 640, 400, 1424, 400);
    ASSERT_EQ(b.w, 178); ASSERT_EQ(b.h, 50); ASSERT_EQ(b.pixels.size(), 178u * 50);
    const auto at = [&](int x) { return b.pixels[size_t(25 * b.w + x)]; };
    const auto red = [](uint32_t v) { return int(v & 255); };
    const auto blue = [](uint32_t v) { return int(v >> 16 & 255); };
    EXPECT_GT(red(at(48)), 200); EXPECT_EQ(blue(at(48)), 0);          // next to the left edge
    EXPECT_GT(blue(at(130)), 200); EXPECT_EQ(red(at(130)), 0);
    EXPECT_LT(red(at(10)), red(at(48))); EXPECT_GT(red(at(10)), 60);
    for (const uint32_t v : b.pixels) ASSERT_EQ(v >> 24, 255u);
    const auto above = app::make_backdrop(page.data(), 640, 640, 400, 640, 480); // 4:3
    EXPECT_EQ(above.w, 80); EXPECT_EQ(above.h, 60);
    EXPECT_FALSE(app::make_backdrop(page.data(), 640, 640, 400, 7, 3).pixels.empty()); // a tiny window
}
TEST(FrameStore, CountsOnlyNewPictures) {
    std::vector<uint8_t> px(3 * 10 * 4);                              // rows of 10 bytes for 4 pixels
    const win32::Frame f{px.data(), 4, 12, 10, 16};
    app::FrameStore store;
    app::Picture p;
    EXPECT_FALSE(store.take(p));
    EXPECT_TRUE(store.store(f)); EXPECT_FALSE(store.store(f));
    px[8] = 1;                                                        // behind the row
    EXPECT_FALSE(store.store(f));
    px[117] = 5;                                                      // the last pixel of the last row
    EXPECT_TRUE(store.store(f));
    EXPECT_EQ(store.stored(), 4u); EXPECT_EQ(store.changed(), 2u);
    ASSERT_TRUE(store.take(p)); EXPECT_FALSE(store.take(p));
    EXPECT_EQ(p.width, 4); EXPECT_EQ(p.height, 12); EXPECT_EQ(p.pixels.size(), 96u); EXPECT_EQ(p.pixels[95], 5);
    EXPECT_FALSE(store.wait_change(2, std::chrono::milliseconds(1)));
    std::thread later([&] { px[0] = 9; store.store(f); });
    EXPECT_TRUE(store.wait_change(2, std::chrono::minutes(2)));
    later.join();
}

namespace {
class Script : public testing::Test {
protected:
    test::Folder folder;
    app::FrameStore frames;
    std::string run(std::string_view text) { // the error, or "ok"
        const auto r = app::run_script(folder.put("script.txt", text), folder / "out", frames, {});
        return r.ok ? "ok" : r.error;
    }
};
} // namespace
TEST_F(Script, MistakesNameTheirLine) {
    EXPECT_EQ(run("# comment\n\n   \nmark begin\n"), "ok");
    EXPECT_EQ(run("mark a\nfly away\n"), "line 2: unknown command fly");
    EXPECT_NE(run("key Nothing\n").find("line 1: unknown key"), std::string::npos);
    EXPECT_EQ(run("shot a.png\n"), "line 1: no picture yet");
    EXPECT_NE(run("screen cellar 1\n").find("cellar"), std::string::npos);
    EXPECT_EQ(run("change 1\n"), "line 1: the picture did not change");
    EXPECT_FALSE(app::run_script(folder / "none.txt", folder / "out", frames, {}).ok);
}
TEST_F(Script, ShotsAreExact) {
    std::vector<uint16_t> px;
    for (uint32_t i = 0; i < 64; ++i) px.push_back(uint16_t(i * 1023));
    frames.store({reinterpret_cast<const uint8_t*>(px.data()), 8, 8, 16, 16});
    ASSERT_EQ(run("shot a.png\nshot b.png\n"), "ok");
    const std::string a = test::contents(folder / "out/a.png");
    EXPECT_EQ(a.substr(1, 3), "PNG"); EXPECT_EQ(a, test::contents(folder / "out/b.png"));
    EXPECT_NE(run("shot no/such/folder/a.png\n").find("cannot write"), std::string::npos);
}
