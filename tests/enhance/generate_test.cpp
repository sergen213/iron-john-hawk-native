#include "../formats/builders.h"
#include "enhance/generate.h"
#include "enhance/sources.h"
#include "pictures.h"
#include <fstream>

using namespace test;
namespace fs = std::filesystem;
namespace {
void write(const fs::path& p, const std::vector<uint8_t>& d) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(d.data()), std::streamsize(d.size()));
}
std::vector<uint8_t> bytes(std::string_view s) { return {s.begin(), s.end()}; }
std::vector<uint16_t> tile(unsigned seed) {
    const Canvas c = painting(64, 40, seed);
    std::vector<uint16_t> out;
    for (const uint32_t v : c.pixels) out.push_back(uint16_t(channel(v, 0) >> 3 << 10 | channel(v, 1) >> 3 << 5 | channel(v, 2) >> 3));
    return out;
}
// A level of 2 x 2 cells of 64 x 40 pixels with one mask, and an animation with one picture and one shadow.
struct Game {
    Folder folder;
    fs::path root = folder.path / "game";
    explicit Game(std::string_view cells = "MAP 1 2\nMAP 3 0\n") {
        std::vector<uint8_t> areas = build::arm({{1, false, false, true}, {2, false, true, false}});
        std::string level = "ID 101\nAREAMASKOFS levels\\one\\a.arm -80 -190\nTILES 0 3\nlevels\\one\\t1.tga\nlevels\\one\\t2.tga\nlevels\\one\\t3.tga\nENDTILES\nMAP 0\nTILEW 64 TILEH 40\nWIDTH 2\nHEIGHT 2\n";
        level += std::string(cells) + "ENDMAP\n";
        std::vector<build::GobFile> files{{"LEVEL.TXT", bytes(level)}, {"A.ARM", areas}};
        for (int i = 1; i <= 3; ++i) files.push_back({"T" + std::to_string(i) + ".TGA", build::tga(64, 40, tile(unsigned(i)))});
        write(root / "levels" / "ONE.GOB", build::gob(files));
        write(root / "Objects.gob", build::gob({{"HERO.GAV", build::gav()}, {"BAD.GAV", bytes("GAVF nonsense")}}));
    }
    formats::GameFiles open() const { std::string error; auto f = formats::GameFiles::open(root, error); EXPECT_TRUE(f) << error; return std::move(*f); }
    Settings settings() const { Settings s; s.game_dir = root; s.upscale_factor = 2; s.background_upscaler = s.sprite_upscaler = Upscaler::Sharp; s.shadows = Shadows::Soft; return s; }
    Paths paths() const { Paths p; p.cache = folder.path / "cache"; return p; }
    Cache cache() const { return Cache(Cache::folder_in(paths().cache)); }
};
constexpr size_t kAll = 3 + 1 + 1 + 1; // tiles, mask, picture, shadow
} // namespace

TEST(Sources, TilesAndMasksFitTheWholeMap) {
    const Game game;
    const auto files = game.open();
    std::string error;
    const auto art = LevelArt::load(files, 101, error);
    ASSERT_TRUE(art) << error;
    EXPECT_FALSE(LevelArt::load(files, 7, error));
    ASSERT_EQ(art->items().size(), 4u);

    Canvas map(128, 80, 0xff000000u);
    for (const auto& item : art->items()) {
        if (item.kind != Kind::Background) continue;
        const Source s = art->source(item);
        for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) map.at(item.x + x, item.y + y) = s.pixels[size_t(y * s.w + x)];
    }
    // The colours are those of a 16-bit display: five bits and a sixth of green that is never set.
    for (const uint32_t v : map.pixels) ASSERT_EQ(channel(v, 1) & 7, channel(v, 1) >> 6 & 3);
    const Canvas whole = big(map, 2, Upscaler::Sharp, Kind::Background);
    for (const auto& item : art->items()) {
        const Source s = art->source(item);
        EXPECT_EQ(s.key, item.key);
        EXPECT_EQ(art->find(item.key), &item);
        const auto out = enlarge({s.pixels.data(), s.w, s.h, s.w}, s.context, 2, Upscaler::Sharp, s.kind, true);
        const Canvas expected = cut(whole, item.x * 2, item.y * 2, item.w * 2, item.h * 2);
        for (size_t i = 0; i < out.size(); ++i) {
            if (alpha(out[i])) { ASSERT_EQ(out[i] & 0xffffff, expected.pixels[i] & 0xffffff) << int(item.kind); }
        }
    }
}

TEST(Sources, LevelsAreLoadedByNumberAndKept) {
    const Game game;
    LevelArts arts(game.root);
    const auto art = arts.get(101);
    ASSERT_TRUE(art);
    EXPECT_FALSE(arts.get(5));
    EXPECT_EQ(arts.get(101), art);
    EXPECT_FALSE(LevelArts(game.folder.path / "nowhere").get(101));
}

TEST(Sources, ATileInSeveralPlacesHasNoSurroundings) {
    const Game game("MAP 1 1\nMAP 2 3\n");
    const auto files = game.open();
    std::string error;
    const auto art = LevelArt::load(files, "levels\\one\\level.txt", error);
    ASSERT_TRUE(art) << error;
    EXPECT_TRUE(art->source(art->items()[0]).context.empty());
    EXPECT_FALSE(art->source(art->items()[1]).context.empty());
}

TEST(Sources, SpritesAreDrawnLikeInTheGame) {
    const Game game;
    const auto files = game.open();
    std::string error;
    const auto sprite = formats::load_sprite(files, "objects\\hero.gav", error);
    ASSERT_TRUE(sprite) << error;
    const auto picture = sprite_source(sprite->pictures[0], sprite->colors());
    ASSERT_TRUE(picture);
    EXPECT_EQ(picture->kind, Kind::Sprite);
    EXPECT_EQ(picture->pixels, (std::vector<uint32_t>{rgb(255, 0, 0), rgb(0, 255, 0), rgb(0, 0, 255), 0, rgb(0, 255, 0), rgb(0, 255, 0)}));
    const auto shadow = sprite_source(sprite->shadows[0], nullptr);
    ASSERT_TRUE(shadow);
    EXPECT_EQ(shadow->kind, Kind::Shadow);
    EXPECT_EQ(shadow->pixels, (std::vector<uint32_t>{0, 0xff000000u, 0xff000000u, 0}));
    EXPECT_NE(picture->key, shadow->key);
    EXPECT_FALSE(sprite_source(sprite->pictures[0], nullptr)); // its colours are missing
}

TEST(Generate, FillsTheCacheOnce) {
    const Game game;
    const Settings s = game.settings();
    size_t last = 0, total = 0;
    const auto progress = [&](size_t done, size_t all, const std::string&) { EXPECT_GE(done, last); EXPECT_LE(done, all); last = done; total = all; return true; };
    auto r = generate(game.root, s, game.cache(), progress, 2);
    EXPECT_EQ(r.error, "");
    EXPECT_EQ(r.made, kAll);
    EXPECT_EQ(r.failed, 0u);
    EXPECT_EQ(last, kAll);
    EXPECT_EQ(total, kAll);
    // What the game asks for is there.
    const auto files = game.open();
    std::string error;
    const auto art = LevelArt::load(files, 101, error);
    for (const auto& item : art->items()) EXPECT_TRUE(game.cache().load(item.key, variant(item.kind, s)));
    last = 0;
    r = generate(game.root, s, game.cache(), progress, 2);
    EXPECT_EQ(r.made, 0u);
    EXPECT_EQ(r.present, kAll);
    // Other settings are other files; Off needs none.
    Settings other = s;
    other.sprite_upscaler = Upscaler::Off;
    other.background_upscaler = Upscaler::Smooth;
    r = generate(game.root, other, game.cache(), {}, 2);
    EXPECT_EQ(r.made, 4u);
    EXPECT_EQ(r.present, 1u); // the shadow is the same
}

TEST(Generate, StopsAndGoesOn) {
    const Game game;
    const Settings s = game.settings();
    auto r = generate(game.root, s, game.cache(), [](size_t done, size_t, const std::string&) { return done < 2; }, 1);
    EXPECT_TRUE(r.cancelled);
    EXPECT_GE(r.made, 2u);
    EXPECT_EQ(game.cache().validate().good, r.made);
    const size_t before = r.made;
    r = generate(game.root, s, game.cache(), {}, 1);
    EXPECT_FALSE(r.cancelled);
    EXPECT_EQ(r.present, before);
    EXPECT_EQ(r.present + r.made, kAll);
    EXPECT_EQ(game.cache().size().files, kAll);
}

TEST(Generate, SaysWhatIsWrong) {
    const Game game;
    EXPECT_NE(generate(game.folder.path / "nowhere", game.settings(), game.cache(), {}).error, "");
    write(game.paths().cache / "enhanced", {1}); // a file where the folder should be
    EXPECT_NE(generate(game.root, game.settings(), game.cache(), {}).error, "");
}

TEST(CommandLine, GeneratesRebuildsAndClears) {
    const Game game;
    const auto run = [&](std::vector<std::string> args) {
        testing::internal::CaptureStdout();
        const int status = run_cli(args, game.settings(), game.paths());
        return std::pair{status, testing::internal::GetCapturedStdout()};
    };
    auto [status, text] = run({"--generate-enhancements", "--threads", "2"});
    EXPECT_EQ(status, 0);
    EXPECT_TRUE(text.starts_with("progress 0 0 ")) << text;
    EXPECT_TRUE(text.contains("progress 6 6 ")) << text;
    std::tie(status, text) = run({"--rebuild-enhancement-cache"});
    EXPECT_EQ(status, 0);
    EXPECT_TRUE(text.contains("6 new, 0 already there")) << text;
    EXPECT_EQ(run({"--clear-enhancement-cache"}).first, 0);
    EXPECT_FALSE(fs::exists(game.cache().folder()));
    EXPECT_EQ(run({"--generate-enhancements", "--threads", "x"}).first, 2);
    EXPECT_EQ(run({}).first, 2);
}
