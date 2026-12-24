#include "pictures.h"
#include <fstream>
#include <set>
#include <sys/wait.h>

using namespace test;
namespace fs = std::filesystem;
namespace {
constexpr Variant kSprite{Kind::Sprite, Upscaler::Sharp, 2, true};
Picture sprite(unsigned seed = 1) {
    Canvas c = painting(61, 47, seed);
    for (int y = 0; y < c.h; ++y) for (int x = 0; x < c.w; ++x) if ((x / 9 + y / 7) % 3 == 0) c.at(x, y) = 0; else if (x % 9 == 0) c.at(x, y) = (c.at(x, y) & 0xffffff) | 0x7f000000;
    return {c.w, c.h, c.pixels};
}
std::vector<char> bytes_of(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
void write(const fs::path& p, const std::vector<char>& d) { std::ofstream(p, std::ios::binary).write(d.data(), std::streamsize(d.size())); }
} // namespace

TEST(Cache, GivesBackWhatWasStored) {
    const Folder f;
    const Cache cache(f.path / "enhanced");
    EXPECT_FALSE(cache.load(5, kSprite));
    EXPECT_FALSE(cache.contains(5, kSprite));
    ASSERT_TRUE(cache.store(5, kSprite, sprite()));
    EXPECT_TRUE(cache.contains(5, kSprite));
    ASSERT_TRUE(cache.load(5, kSprite));
    EXPECT_EQ(cache.load(5, kSprite)->pixels, sprite().pixels);

    const Canvas map = painting(130, 77);
    ASSERT_TRUE(cache.store(6, {Kind::Background, Upscaler::Sharp, 2, false}, {map.w, map.h, map.pixels}));
    EXPECT_EQ(cache.load(6, {Kind::Background, Upscaler::Sharp, 2, false})->pixels, map.pixels);
    Picture shadow = sprite();
    for (auto& v : shadow.pixels) v &= 0xff000000u;
    ASSERT_TRUE(cache.store(7, {Kind::Shadow, Upscaler::Smooth, 2, true}, shadow));
    EXPECT_EQ(cache.load(7, {Kind::Shadow, Upscaler::Smooth, 2, true})->pixels, shadow.pixels);
    EXPECT_EQ(cache.size().files, 3u);
    EXPECT_FALSE(cache.store(8, kSprite, {0, 0, {}}));
    EXPECT_FALSE(cache.store(8, kSprite, {4, 4, {1, 2, 3}}));
}

TEST(Cache, TheSamePictureIsTheSameFile) {
    const Folder f, g;
    const Cache one(f.path), two(g.path);
    for (const auto& cache : {one, two}) ASSERT_TRUE(cache.store(5, kSprite, sprite()));
    EXPECT_EQ(bytes_of(one.path(5, kSprite)), bytes_of(two.path(5, kSprite)));
}

TEST(Cache, KeepsEveryValue) { // all widths of the packing, and lengths around its groups
    const Folder f;
    const Cache cache(f.path);
    std::mt19937 random(3);
    for (int w = 1; w < 140; w += w < 20 ? 1 : 13) for (int bits = 0; bits <= 8; bits += 4) {
        Picture p{w, 7, std::vector<uint32_t>(size_t(w) * 7)};
        for (auto& v : p.pixels) v = uint32_t(random()) & uint32_t((1u << bits) - 1) * 0x01010101u;
        ASSERT_TRUE(cache.store(9, kSprite, p));
        const auto back = cache.load(9, kSprite);
        ASSERT_TRUE(back) << w << ' ' << bits;
        ASSERT_EQ(back->pixels, p.pixels) << w << ' ' << bits;
    }
}

TEST(Cache, EverySettingHasItsOwnFile) {
    const Cache cache("x");
    std::set<fs::path> names;
    for (int k = 0; k < kKinds; ++k) for (const auto a : {Upscaler::Smooth, Upscaler::Sharp, Upscaler::Xbrz}) for (int f = 2; f <= 4; ++f) for (const bool soft : {false, true})
        for (const uint64_t key : {1ull, 1ull << 60}) names.insert(cache.path(key, {Kind(k), a, f, soft}));
    EXPECT_EQ(names.size(), size_t(5 * 3 * 3 * 2 * 2));
}

TEST(Cache, DamagedFilesAreMissesAndGo) {
    const Folder f;
    const Cache cache(f.path);
    ASSERT_TRUE(cache.store(5, kSprite, sprite()));
    const fs::path file = cache.path(5, kSprite);
    const auto good = bytes_of(file);
    for (size_t at = 0; at < good.size(); at += at < 64 ? 1 : 97) {
        auto bad = good;
        bad[at] = char(bad[at] ^ 0x10);
        write(file, bad);
        ASSERT_FALSE(cache.load(5, kSprite)) << "byte " << at;
        ASSERT_FALSE(fs::exists(file));
    }
    for (const size_t length : {size_t(0), size_t(20), size_t(56), good.size() / 2, good.size() - 1}) {
        write(file, {good.begin(), good.begin() + ptrdiff_t(length)});
        EXPECT_FALSE(cache.contains(5, kSprite)) << length;
        EXPECT_FALSE(cache.load(5, kSprite)) << length;
    }
    // A sound file under the wrong name is no answer either.
    ASSERT_TRUE(cache.store(6, kSprite, sprite()));
    write(file, bytes_of(cache.path(6, kSprite)));
    EXPECT_FALSE(cache.load(5, kSprite));
    auto bad = good;
    bad.back() = char(bad.back() ^ 1);
    write(file, bad);
    const auto v = cache.validate();
    EXPECT_EQ(v.good, 1u);
    EXPECT_EQ(v.damaged, 1u);
    EXPECT_FALSE(fs::exists(file));
}

TEST(Cache, ClearLeavesOtherFilesAlone) {
    const Folder f;
    const Cache cache(f.path / "enhanced");
    ASSERT_TRUE(cache.store(5, kSprite, sprite()));
    const fs::path mine = cache.path(5, kSprite).parent_path() / "notes.txt";
    write(mine, {'a'});
    EXPECT_TRUE(cache.clear());
    EXPECT_EQ(cache.size().files, 0u);
    EXPECT_TRUE(fs::exists(mine));
    fs::remove(mine);
    ASSERT_TRUE(cache.store(5, kSprite, sprite()));
    EXPECT_TRUE(cache.clear());
    EXPECT_FALSE(fs::exists(cache.folder()));
    EXPECT_TRUE(cache.clear());
}

TEST(Cache, LimitRemovesTheLongestUnused) {
    const Folder f;
    const Cache cache(f.path);
    const auto now = fs::file_time_type::clock::now();
    for (uint64_t k = 1; k <= 4; ++k) {
        ASSERT_TRUE(cache.store(k, kSprite, sprite(unsigned(k))));
        fs::last_write_time(cache.path(k, kSprite), now - std::chrono::hours(10 - k));
    }
    EXPECT_TRUE(cache.load(1, kSprite)); // used just now
    const uint64_t keep = fs::file_size(cache.path(1, kSprite)) + fs::file_size(cache.path(4, kSprite)) + 10;
    cache.limit(keep);
    EXPECT_TRUE(cache.contains(1, kSprite));
    EXPECT_FALSE(cache.contains(2, kSprite));
    EXPECT_FALSE(cache.contains(3, kSprite));
    EXPECT_TRUE(cache.contains(4, kSprite));
    EXPECT_LE(cache.size().bytes, keep);
}

TEST(Cache, SeveralProcessesWriteTheSameFiles) {
    const Folder f;
    const Cache cache(f.path);
    const Picture p = sprite();
    std::vector<pid_t> children;
    for (int c = 0; c < 4; ++c) {
        const pid_t child = ::fork();
        if (!child) {
            bool ok = true;
            for (int i = 0; i < 60; ++i) {
                const uint64_t key = uint64_t(i % 5);
                ok = cache.store(key, kSprite, p) && ok;
                const auto read = cache.load(key, kSprite); // always there and whole: a file is replaced in one step
                ok = ok && read && read->pixels == p.pixels;
            }
            ::_exit(ok ? 0 : 1);
        }
        children.push_back(child);
    }
    for (const pid_t child : children) { int status = 1; ::waitpid(child, &status, 0); EXPECT_EQ(status, 0); }
    EXPECT_EQ(cache.size().files, 5u);
    EXPECT_EQ(cache.validate().good, 5u);
    size_t entries = 0;
    for (const auto& e : fs::recursive_directory_iterator(f.path)) entries += e.is_regular_file();
    EXPECT_EQ(entries, 5u); // no temporary files left
}
