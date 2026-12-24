// The software replay behind --check-scene. The expected values follow from the program's instructions at 0x4026cc, 0x402728,
// 0x4027dc and 0x40fa94, written down here once more.
#include "scene/replay.h"
#include <gtest/gtest.h>
#include <random>

using namespace ijh::scene;
namespace {
uint32_t wide(uint16_t v) { const uint32_t r = v >> 11, g = v >> 5 & 63, b = v & 31; return (r << 3 | r >> 2) | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2) << 16 | 0xff000000u; }
ImagePtr image(int w, int h, std::vector<uint32_t> px, bool shadow = false, bool five = false) {
    Image i;
    i.w = w; i.h = h; i.rgba = std::move(px); i.shadow = shadow; i.five_bits = five;
    return std::make_shared<Image>(std::move(i));
}
ImagePtr dot(uint16_t v) { return image(1, 1, {wide(v)}); }
Sprite sprite(ImagePtr i, int x, int y, Mix m = Mix::Opaque) { Sprite s; s.image = std::move(i); s.x = x; s.y = y; s.mix = m; return s; }
std::vector<uint16_t> replayed(const Scene& s) { std::vector<uint16_t> out; replay(s, out); return out; }
uint16_t over(uint16_t below, uint16_t color, Mix m) {
    Scene s;
    s.width = s.height = 1;
    s.sprites = {sprite(dot(below), 0, 0), sprite(dot(color), 0, 0, m)};
    return replayed(s)[0];
}
} // namespace

TEST(Replay, EveryColourSurvives) {
    std::vector<uint32_t> px;
    for (uint32_t v = 0; v < 65536; ++v) px.push_back(wide(uint16_t(v)));
    Scene s;
    s.width = s.height = 256;
    s.sprites = {sprite(image(256, 256, px), 0, 0)};
    const auto out = replayed(s);
    for (uint32_t v = 0; v < 65536; ++v) ASSERT_EQ(out[v], v);
}
TEST(Replay, HalfTransparentIsTheMeanWithoutTheLowestBits) {
    EXPECT_EQ(over(0xffff, 0x0000, Mix::Half), 0x7bdf);
    EXPECT_EQ(over(0x0000, 0xffff, Mix::Half), 0x7bdf);
    EXPECT_EQ(over(0xf800, 0x001f, Mix::Half), 0x780f);
    EXPECT_EQ(over(0x0821, 0x0821, Mix::Half), 0x0020);               // red 1 and blue 1 are lost, green 1 stays as the program has it
}
TEST(Replay, ShadowHalvesWhatIsBelow) {
    Scene s;
    s.width = 2; s.height = 1;
    s.sprites = {sprite(image(2, 1, {wide(0xffff), wide(0xffff)}), 0, 0), sprite(image(2, 1, {0xff000000u, 0}, true), 0, 0, Mix::Shadow)};
    EXPECT_EQ(replayed(s), (std::vector<uint16_t>{0x7bdf, 0xffff}));
}
// The program clears bit 6 where bit 5 is meant. So the lowest bit of green takes part, and it also decides whether blue counts
// as too bright.
TEST(Replay, AddingStopsAtFullBrightness) {
    EXPECT_EQ(over(0x8000, 0x8000, Mix::Add), 0xf000); EXPECT_EQ(over(0x4000, 0x3000, Mix::Add), 0x7000);
    EXPECT_EQ(over(0x0010, 0x0010, Mix::Add), 0x003e); EXPECT_EQ(over(0x0400, 0x0400, Mix::Add), 0x0f80);
    EXPECT_EQ(over(0x0020, 0x0002, Mix::Add), 0x003e);                // a little green makes full blue
    std::mt19937 random(5);
    for (int i = 0; i < 20'000; ++i) {
        const uint32_t a = random() & 0xffff, b = random() & 0xffff;
        const uint32_t red = (a >> 12) + (b >> 12), blue = (a >> 1 & 15) + (b >> 1 & 15), low = (a >> 5 & 1) + (b >> 5 & 1) + (blue >> 4), high = (a >> 7 & 15) + (b >> 7 & 15);
        const uint32_t want = std::min(red, 15u) << 12 | (high >> 4) << 11 | std::min(high, 15u) << 7 | low >> 1 << 6 | (low & 1) << 5 | (low & 1 ? 15 : blue & 15) << 1;
        ASSERT_EQ(over(uint16_t(a), uint16_t(b), Mix::Add), want) << std::hex << a << " + " << b;
    }
}
TEST(Replay, LightScalesFiveBits) {
    // c * (light + 1) >> 8 for each of the three, and green loses its sixth bit even in full light.
    EXPECT_EQ(to_565(wide(0xffff), {255, 255, 255}, false), 0xffff);
    EXPECT_EQ(to_565(wide(0xffff), {255, 255, 255}, true), 0xffdf);
    EXPECT_EQ(to_565(wide(0xffff), {127, 63, 0}, false), 15 << 11 | 7 << 6 | 0);
    for (int l = 0; l < 256; ++l) for (uint32_t c = 0; c < 32; ++c)
        ASSERT_EQ(to_565(wide(uint16_t(c << 11 | c << 6 | c)), {uint8_t(l), uint8_t(l), uint8_t(l)}, true), uint16_t((c * uint32_t(l + 1) >> 8) * 0x0841)) << l << " " << c;
}
TEST(Replay, MirrorsClipsAndEdges) {
    std::vector<uint32_t> px;
    for (uint16_t i = 1; i <= 12; ++i) px.push_back(wide(i));
    px[5] = 0; // a hole in the second row, second column
    Scene s;
    s.width = 6; s.height = 4;
    auto a = sprite(image(4, 3, px), -1, 2);
    EXPECT_EQ((s.sprites = {a}, replayed(s)), (std::vector<uint16_t>{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 3, 4, 0, 0, 0, 0, 7, 8, 0, 0, 0}));
    a.mirrored = true; a.x = 3; a.y = -1;
    EXPECT_EQ((s.sprites = {a}, replayed(s)), (std::vector<uint16_t>{0, 0, 0, 8, 7, 0, 0, 0, 0, 12, 11, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}));
    a.mirrored = false; a.x = 1; a.y = 0;
    a.clip_x = 2; a.clip_y = 1; a.clip_w = 2; a.clip_h = 5;
    EXPECT_EQ((s.sprites = {a}, replayed(s)), (std::vector<uint16_t>{0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 0, 10, 11, 0, 0, 0, 0, 0, 0, 0, 0}));
}
TEST(Replay, ScannedRowLosesItsRed) {
    Scene s;
    s.width = 1; s.height = 3;
    auto a = sprite(image(1, 3, {wide(0xffff), wide(0xffff), wide(0xffff)}), 0, 0);
    a.scan_row = 1;
    s.sprites = {a};
    EXPECT_EQ(replayed(s), (std::vector<uint16_t>{0xffff, 0x03ff, 0xffff}));
}
TEST(Replay, TilesLieBelowSprites) {
    Scene s;
    s.width = s.height = 1;
    s.tiles = {sprite(dot(0x1111), 0, 0)};
    s.sprites = {sprite(dot(0x2222), 0, 0)};
    EXPECT_EQ(replayed(s)[0], 0x2222);
}
