#include "support/folder.h"
#include "support/smacker_film.h"
#include "video/smacker.h"
#include <algorithm>
#include <cstdlib>
#include <gtest/gtest.h>
#include <strings.h>

namespace fs = std::filesystem;
using ijh::test::SmackerFilm;
using ijh::video::Smacker;
namespace {
constexpr SmackerFilm::Palette kDay{{{0, 0, 0}, {63, 0, 0}, {0, 63, 0}, {10, 20, 30}}}, kNight{{{0, 0, 0}, {5, 0, 0}, {0, 5, 0}, {1, 2, 3}}};

class Film : public testing::Test {
protected:
    ijh::test::Folder folder;
    std::string error;
    std::unique_ptr<Smacker> open(std::string_view bytes) { return Smacker::open(folder.put("film ü.smk", bytes), error); }
};
std::array<uint8_t, 3> color(const Smacker& m, int x, int y) {
    const size_t i = m.pixels()[size_t(y) * size_t(m.width()) + size_t(x)];
    return {m.palette()[i * 3], m.palette()[i * 3 + 1], m.palette()[i * 3 + 2]};
}
std::array<uint8_t, 3> shown(const SmackerFilm::Color& c) { return {SmackerFilm::level(c[0]), SmackerFilm::level(c[1]), SmackerFilm::level(c[2])}; }
bool plain(const Smacker& m, uint8_t index) { return std::ranges::all_of(m.pixels(), [&](uint8_t v) { return v == index; }); }
} // namespace

TEST_F(Film, PicturesPalettesAndSpeed) {
    SmackerFilm f;
    f.speed = -4200;
    f.add(SmackerFilm::One, kDay).cells[9] = SmackerFilm::High;       // second row, second column
    f.add(SmackerFilm::Keep).cells[0] = SmackerFilm::Two;
    f.add(SmackerFilm::Keep, kNight);
    const auto m = open(f.bytes());
    ASSERT_TRUE(m) << error;
    EXPECT_EQ(m->width(), 32); EXPECT_EQ(m->height(), 16); EXPECT_EQ(m->frames(), 3); EXPECT_EQ(m->index(), -1);
    EXPECT_NEAR(m->frame_ms(), 42, 1e-6);
    EXPECT_TRUE(m->audio().pcm.empty());

    ASSERT_TRUE(m->next());
    EXPECT_TRUE(m->palette_changed()); EXPECT_EQ(m->index(), 0);
    EXPECT_EQ(m->pixels()[0], 1); EXPECT_EQ(m->pixels()[4 * 32 + 4], 200); EXPECT_EQ(m->pixels()[8 * 32 + 4], 1);
    EXPECT_EQ(color(*m, 0, 0), shown(kDay[1])); EXPECT_EQ(color(*m, 7, 7), shown(kDay[3]));
    ASSERT_TRUE(m->next());
    EXPECT_FALSE(m->palette_changed());
    EXPECT_EQ(m->pixels()[0], 2); EXPECT_EQ(m->pixels()[4], 1); EXPECT_EQ(m->pixels()[4 * 32 + 4], 200); // the rest stays
    ASSERT_TRUE(m->next());
    EXPECT_TRUE(m->palette_changed());
    EXPECT_EQ(color(*m, 0, 0), shown(kNight[2]));
    EXPECT_FALSE(m->next());
    EXPECT_EQ(m->index(), 2); EXPECT_EQ(m->pixels()[0], 2);
}
TEST_F(Film, SoundIsCompleteAndUnchanged) {
    SmackerFilm f;
    f.sound = true;
    std::vector<int16_t> all;
    for (int i = 0; i < 4; ++i) {
        auto& frame = f.add(SmackerFilm::One, i ? std::nullopt : std::optional(kDay));
        for (int k = 0; k < 2205 * 2; ++k) frame.sound.push_back(int16_t(i * 9000 + k));
        all.insert(all.end(), frame.sound.begin(), frame.sound.end());
    }
    const auto m = open(f.bytes());
    ASSERT_TRUE(m) << error;
    EXPECT_EQ(m->audio().rate, SmackerFilm::rate); EXPECT_EQ(m->audio().channels, 2);
    EXPECT_EQ(m->audio().pcm, all);
    EXPECT_EQ(m->frames(), 4);
}
TEST_F(Film, CutOffFileShowsWhatIsThere) {
    SmackerFilm f;
    f.add(SmackerFilm::One, kDay);
    for (int i = 0; i < 9; ++i) f.add(SmackerFilm::Two);
    const std::string whole = f.bytes();
    const auto m = open(std::string_view(whole).substr(0, whole.size() - 40)); // five pictures of eight bytes are missing
    ASSERT_TRUE(m) << error;
    EXPECT_GE(m->frames(), 2); EXPECT_LT(m->frames(), 10);
    ASSERT_TRUE(m->next()); EXPECT_TRUE(plain(*m, 1));
    ASSERT_TRUE(m->next()); EXPECT_TRUE(plain(*m, 2));
}
TEST_F(Film, UnusableFilesAreExplained) {
    EXPECT_FALSE(Smacker::open("/nonexistent/film.smk", error)); EXPECT_FALSE(error.empty());
    SmackerFilm good, none;
    good.add(SmackerFilm::One, kDay);
    for (const std::string& bad : {std::string(), std::string(5000, 'x'), none.bytes(), good.bytes().substr(0, 60), "BIK2" + good.bytes().substr(4)}) {
        error.clear();
        EXPECT_FALSE(open(bad)) << bad.size() << " bytes";
        EXPECT_FALSE(error.empty()) << bad.size() << " bytes";
    }
}
TEST_F(Film, DamageNeverLeavesThePicture) {
    SmackerFilm f;
    f.sound = true;
    for (int i = 0; i < 6; ++i) f.add(SmackerFilm::Cell(1 + i % 3), i % 2 ? std::nullopt : std::optional(kDay)).sound.assign(200, int16_t(i));
    const std::string whole = f.bytes();
    uint32_t random = 1;
    const auto next = [&] { random = random * 1664525 + 1013904223; return random >> 8; };
    for (int round = 0; round < 400; ++round) {
        std::string bytes = whole;
        for (uint32_t n = 1 + next() % 4; n; --n) bytes[next() % bytes.size()] = char(next());
        const auto m = open(bytes);
        if (!m) { EXPECT_FALSE(error.empty()); continue; }
        ASSERT_LE(m->width(), 4096); ASSERT_LE(m->height(), 4096);
        for (int i = 0; i < 20; ++i) m->next(); // may fail, must not crash
        ASSERT_EQ(m->pixels().size(), size_t(m->width()) * size_t(m->height()));
    }
}

TEST(OriginalFilms, EveryFilmDecodes) {
    const char* game = std::getenv("IJH_GAME_DIR");
    if (!game) GTEST_SKIP() << "IJH_GAME_DIR is not set";
    int films = 0;
    for (const auto& e : fs::recursive_directory_iterator(game)) {
        if (strcasecmp(e.path().extension().c_str(), ".smk") != 0) continue;
        SCOPED_TRACE(e.path().filename().string());
        std::string error;
        const auto m = Smacker::open(e.path(), error);
        ASSERT_TRUE(m) << error;
        ++films;
        EXPECT_GT(m->frame_ms(), 20); EXPECT_LT(m->frame_ms(), 200);
        for (int i = 0; i < std::min(m->frames(), 60); ++i) ASSERT_TRUE(m->next()) << "picture " << i;
        const auto& a = m->audio();
        if (a.pcm.empty()) continue;
        const double seconds = double(a.pcm.size()) / a.channels / a.rate, pictures = m->frames() * m->frame_ms() / 1000;
        EXPECT_NEAR(seconds, pictures, 1.5);
    }
    EXPECT_GT(films, 0);
}
