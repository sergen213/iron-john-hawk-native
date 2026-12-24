#include "enhance/kernels.h"
#include "enhance/key.h"
#include "pictures.h"
#include <array>

using namespace test;
namespace {
constexpr Upscaler kAll[] = {Upscaler::Off, Upscaler::Smooth, Upscaler::Sharp, Upscaler::Xbrz};
constexpr Upscaler kFilters[] = {Upscaler::Smooth, Upscaler::Sharp, Upscaler::Xbrz};
struct Case { Upscaler algorithm; int factor; };
std::string name(const testing::TestParamInfo<Case>& i) {
    return std::array{"Off", "Smooth", "Sharp", "Xbrz"}[size_t(i.param.algorithm)] + std::to_string(i.param.factor);
}
class Enlarge : public testing::TestWithParam<Case> {};
std::vector<Case> cases() { std::vector<Case> c; for (auto a : kAll) for (int f : {2, 3, 4}) c.push_back({a, f}); return c; }
INSTANTIATE_TEST_SUITE_P(All, Enlarge, testing::ValuesIn(cases()), name);
} // namespace

TEST_P(Enlarge, TilesFitTogetherLikeTheWholePicture) {
    const auto [a, f] = GetParam();
    const Canvas map = painting(90, 72);
    const Canvas whole = big(map, f, a, Kind::Background);
    for (int ty = 0; ty < 3; ++ty) for (int tx = 0; tx < 3; ++tx) {
        const Canvas tile = cut(map, tx * 30, ty * 24, 30, 24);
        const Canvas part = big(tile, f, a, Kind::Background, true, surroundings(map, tx * 30, ty * 24, 30, 24));
        ASSERT_EQ(part.pixels, cut(whole, tx * 30 * f, ty * 24 * f, 30 * f, 24 * f).pixels) << tx << ' ' << ty;
    }
}

TEST_P(Enlarge, SceneryHasTheColoursOfTheBackground) {
    const auto [a, f] = GetParam();
    const Canvas map = painting(80, 70);
    const Canvas whole = big(map, f, a, Kind::Background);
    Canvas piece = cut(map, 20, 15, 40, 35);
    for (int y = 0; y < piece.h; ++y) for (int x = 0; x < piece.w; ++x) if (std::hypot(x - 20, y - 17) > 15) piece.at(x, y) &= 0xffffff;
    for (const bool soft : {false, true}) {
        const Canvas out = big(piece, f, a, Kind::Scenery, soft, surroundings(map, 20, 15, 40, 35));
        size_t visible = 0;
        for (int y = 0; y < out.h; ++y) for (int x = 0; x < out.w; ++x) {
            if (!alpha(out.at(x, y))) continue;
            ++visible;
            ASSERT_EQ(out.at(x, y) & 0xffffff, whole.at(20 * f + x, 15 * f + y) & 0xffffff) << x << ' ' << y;
        }
        EXPECT_GT(visible, size_t(600 * f * f));
    }
}

TEST_P(Enlarge, ShiftedCopiesGiveTheSamePixels) {
    const auto [a, f] = GetParam();
    const Canvas s = shape(24, 26, [](double x, double y) { return std::hypot(x - 12, y - 13) < 9 || std::abs(x - y) < 0.8; });
    const Canvas first = big(s, f, a, Kind::Sprite);
    for (const auto& [dx, dy] : {std::pair{1, 0}, {0, 1}, {5, 3}, {9, 8}}) {
        Canvas moved(40, 40);
        for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) moved.at(x + dx, y + dy) = s.at(x, y);
        const Canvas out = cut(big(moved, f, a, Kind::Sprite), dx * f, dy * f, s.w * f, s.h * f);
        for (size_t i = 0; i < out.pixels.size(); ++i) {
            if (alpha(first.pixels[i]) || alpha(out.pixels[i])) { ASSERT_EQ(out.pixels[i], first.pixels[i]) << dx << ' ' << dy << " at " << i; }
        }
    }
}

TEST_P(Enlarge, ColoursUnderTransparentPixelsDoNotMatter) {
    const auto [a, f] = GetParam();
    const auto inside = [](double x, double y) { return std::hypot(x - 15, y - 15) < 11 && std::hypot(x - 18, y - 12) > 3; };
    for (const Kind k : {Kind::Sprite, Kind::Interface})
        for (const bool soft : {false, true})
            EXPECT_EQ(big(shape(30, 30, inside, 0), f, a, k, soft).pixels, big(shape(30, 30, inside, 0xff00ff), f, a, k, soft).pixels);
}

TEST_P(Enlarge, APlainSpriteStaysPlain) { // a fringe would show the colour of something else
    const auto [a, f] = GetParam();
    Canvas s(30, 30, 0x00ff00ff);
    for (int y = 0; y < 30; ++y) for (int x = 0; x < 30; ++x) if (std::hypot(x - 14.5, y - 14.5) < 10) s.at(x, y) = rgb(66, 132, 33);
    for (const uint32_t v : big(s, f, a, Kind::Sprite).pixels) { if (alpha(v)) { ASSERT_EQ(v & 0xffffff, rgb(66, 132, 33) & 0xffffff); } }
}

TEST_P(Enlarge, ColoursStayBetweenTheirNeighbours) {
    const auto [a, f] = GetParam();
    const Canvas map = painting(50, 40, 3);
    const Canvas out = big(map, f, a, Kind::Background);
    for (int y = 0; y < out.h; ++y) for (int x = 0; x < out.w; ++x) for (int k = 0; k < 3; ++k) {
        int lo = 255, hi = 0; // the smoothing of steps looks three pixels far, the filters choose between the nearest two or three
        for (int dy = -2; dy <= 2; ++dy) for (int dx = -2; dx <= 2; ++dx) {
            const int v = channel(map.at(std::clamp(x / f + dx, 0, 49), std::clamp(y / f + dy, 0, 39)), k);
            lo = std::min(lo, v); hi = std::max(hi, v);
        }
        ASSERT_GE(channel(out.at(x, y), k), lo - 4) << x << ' ' << y;
        ASSERT_LE(channel(out.at(x, y), k), hi + 4) << x << ' ' << y;
    }
}

TEST_P(Enlarge, AHardEdgeDoesNotRing) {
    const auto [a, f] = GetParam();
    Canvas c(24, 24);
    for (int y = 0; y < 24; ++y) for (int x = 0; x < 24; ++x) c.at(x, y) = x * 2 + y < 36 ? rgb(41, 41, 41) : rgb(206, 206, 206);
    for (const uint32_t v : big(c, f, a, Kind::Background).pixels) { ASSERT_GE(channel(v, 1), 41); ASSERT_LE(channel(v, 1), 206); }
}

TEST_P(Enlarge, SoftContoursKeepTheSizeOfTheShape) {
    const auto [a, f] = GetParam();
    const std::pair<const char*, std::function<bool(double, double)>> shapes[] = {
        {"disc", [](double x, double y) { return std::hypot(x - 24, y - 24) < 17; }},
        {"flat ellipse", [](double x, double y) { return std::hypot((x - 24) / 21, (y - 24) / 7) < 1; }},
        {"slanted bar", [](double x, double y) { return std::abs(0.35 * (x - 24) + 0.94 * (y - 24)) < 2.6 && std::abs(x - 24) < 19; }},
        {"line", [](double x, double y) { return std::abs(y - 10 - x / 3) < 0.5 && x > 4 && x < 44; }},
        {"with hole", [](double x, double y) { return std::hypot(x - 24, y - 24) < 17 && std::hypot(x - 24, y - 24) > 9; }}};
    for (const auto& [text, inside] : shapes)
        for (const Kind k : {Kind::Sprite, Kind::Shadow, Kind::Scenery}) {
            const Canvas s = shape(48, 48, inside);
            // A line of single pixels has no size of its own that a round end could keep.
            EXPECT_NEAR(area(big(s, f, a, k)) / f / f / area(s), 1, text == std::string_view("line") ? 0.07 : 0.01) << text << ' ' << int(k);
        }
}

TEST_P(Enlarge, EveryPixelKeepsItsSide) { // thin parts stay and nothing grows shut
    const auto [a, f] = GetParam();
    const double slack = f == 2 ? 48 : 0; // no output pixel lies on the centre of a source pixel, all four lean outwards
    std::mt19937 random(5);
    Canvas s(40, 40);
    for (auto& v : s.pixels) v = random() % 100 < 45 ? rgb(90, 90, 90) : 0;
    const Canvas out = big(s, f, a, Kind::Sprite);
    for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) {
        double middle = 0;
        for (int j = (f - 1) / 2; j <= f / 2; ++j) for (int i = (f - 1) / 2; i <= f / 2; ++i) middle += alpha(out.at(x * f + i, y * f + j));
        middle /= f % 2 ? 1 : 4;
        if (alpha(s.at(x, y))) { ASSERT_GT(middle, 127 - slack) << x << ' ' << y; } else { ASSERT_LT(middle, 128 + slack) << x << ' ' << y; }
    }
}

TEST_P(Enlarge, HardEdgesAreTheOriginalMask) {
    const auto [a, f] = GetParam();
    const Canvas s = shape(20, 20, [](double x, double y) { return x + y > 14 && x < 17; });
    for (const Kind k : {Kind::Sprite, Kind::Shadow, Kind::Scenery, Kind::Interface}) {
        const Canvas out = big(s, f, a, k, false);
        for (int y = 0; y < out.h; ++y) for (int x = 0; x < out.w; ++x) ASSERT_EQ(alpha(out.at(x, y)), alpha(s.at(x / f, y / f)));
    }
}

TEST_P(Enlarge, FlatColoursAreExact) {
    const auto [a, f] = GetParam();
    for (const uint32_t colour : {rgb(0, 0, 0), rgb(255, 255, 255), rgb(8, 132, 247)})
        for (const uint32_t v : big(Canvas(12, 9, colour), f, a, Kind::Background).pixels) ASSERT_EQ(v, colour);
}

TEST(EnlargeDetails, StepsAreSmoothedAndFineLinesStay) {
    // A slow gradient in 5-bit steps comes out with values in between.
    Canvas slope(64, 24);
    for (int y = 0; y < 24; ++y) for (int x = 0; x < 64; ++x) { const int s = 10 + x / 16; const int v = s << 3 | s >> 2; slope.at(x, y) = rgb(v, v / 2 * 2, 100); }
    int widest = 0;
    const Canvas out = big(slope, 4, Upscaler::Sharp, Kind::Background);
    for (int x = 1; x < out.w; ++x) widest = std::max(widest, std::abs(channel(out.at(x, 40), 0) - channel(out.at(x - 1, 40), 0)));
    EXPECT_LT(widest, 7);
    // A line one step darker than its surroundings is a drawing, not an error of the reduction.
    Canvas line(32, 32, rgb(99, 99, 99));
    for (int i = 0; i < 32; ++i) line.at(i, 16) = rgb(90, 90, 90);
    const Canvas drawn = big(line, 4, Upscaler::Sharp, Kind::Background);
    int darkest = 255;
    for (int y = 0; y < drawn.h; ++y) darkest = std::min(darkest, channel(drawn.at(64, y), 1));
    EXPECT_LE(darkest, 93);
}

TEST(EnlargeDetails, ASlantedEdgeBecomesStraight) {
    const Canvas s = shape(60, 40, [](double x, double y) { return y > 8 + x * 0.4; });
    const Canvas out = big(s, 4, Upscaler::Sharp, Kind::Sprite);
    double worst = 0;
    for (int x = 40; x < 200; ++x) {
        double edge = 0; // first row of the shape in this column, with part of a pixel
        for (int y = 0; y < out.h - 24; ++y) edge += 1 - alpha(out.at(x, y)) / 255.0;
        worst = std::max(worst, std::abs(edge - (32 + (x + 0.5) * 0.4)));
    }
    EXPECT_LT(worst, 2.0); // the steps of the source are 4 pixels high
}

TEST(EnlargeDetails, ShadowsAreBlackWithSmoothCoverage) {
    const Canvas s = shape(30, 30, [](double x, double y) { return std::hypot(x - 15, y - 15) < 10; });
    size_t between = 0;
    for (const uint32_t v : big(s, 4, Upscaler::Smooth, Kind::Shadow).pixels) { ASSERT_EQ(v & 0xffffff, 0u); between += alpha(v) > 0 && alpha(v) < 255; }
    EXPECT_GT(between, 200u);
}

TEST(EnlargeDetails, TinyAndEmptyPictures) {
    EXPECT_TRUE(enlarge({}, {}, 4, Upscaler::Sharp, Kind::Sprite, true).empty());
    for (const auto a : kFilters) for (const Kind k : {Kind::Background, Kind::Sprite, Kind::Scenery, Kind::Interface, Kind::Shadow}) {
        EXPECT_GT(alpha(big(Canvas(1, 1, rgb(9, 9, 9)), 4, a, k).at(1, 1)), 127) << int(k);
        big(Canvas(3, 1, rgb(1, 2, 3)), 3, a, k);
        for (const uint32_t v : big(Canvas(5, 5), 2, a, k).pixels) EXPECT_EQ(v & 0xffffff, 0u);
    }
    // Rows of a larger picture.
    const Canvas map = painting(30, 20);
    EXPECT_EQ(enlarge({&map.pixels[5 * 30 + 4], 10, 8, 30}, {}, 3, Upscaler::Sharp, Kind::Background, true), big(cut(map, 4, 5, 10, 8), 3, Upscaler::Sharp, Kind::Background).pixels);
}

TEST(Kernels, BothVariantsGiveTheSameBits) {
    if (!__builtin_cpu_supports("avx2")) GTEST_SKIP();
    constexpr int n = 101;
    std::mt19937 random(11);
    std::array<std::array<std::vector<float>, 3>, 6> rows;
    for (auto& r : rows) for (auto& c : r) { c.resize(n + 8); for (float& v : c) v = float(random() % 256) / 255; }
    const auto row = [&](int i) { return Row3{{rows[size_t(i)][0].data() + 4, rows[size_t(i)][1].data() + 4, rows[size_t(i)][2].data() + 4}}; };
    const auto run = [&](const Kernels& k) {
        std::vector<std::vector<float>> out;
        const auto fresh = [&] { out.emplace_back(n, 0.25f); return out.back().data(); };
        out.reserve(100);
        const auto three = [&] { return Out3{{fresh(), fresh(), fresh()}}; };
        std::array<std::vector<float>, 4> lumas;
        const Row3 four[4] = {row(0), row(1), row(2), row(3)};
        const float* l[4];
        for (int i = 0; i < 4; ++i) {
            auto& v = lumas[size_t(i)]; v.resize(n + 8);
            Row3 from = four[i]; for (auto& c : from.c) c -= 4;
            k.luma(from, n + 8, v.data()); l[i] = v.data() + 4;
        }
        k.easu(four, l, n, 0.375f, 0.875f, three());
        k.rcas(row(0), row(1), row(2), n, 0.7f, three());
        const float* six[6]; for (int i = 0; i < 6; ++i) six[i] = row(i).c[0];
        const float weights[6] = {0.02f, -0.1f, 0.6f, 0.55f, -0.09f, 0.02f};
        k.lanczos(six, weights, n, fresh());
        k.weighted(six, weights, 5, n, fresh());
        k.coverage(six[0], six[1], six[2], n, 1.5f, fresh());
        const Out3 sum = three();
        float* const total = fresh();
        k.sigma_tap(row(0), row(1), row(4).c[1], n, 0.3f, sum, total);
        k.sigma_end(row(0), {{sum.c[0], sum.c[1], sum.c[2]}}, total, n, 0.01f, 0.02f, three());
        return out;
    };
    EXPECT_EQ(run(kernels_base), run(kernels_avx2));
}

// The names of all files in the caches of users hang on these values. If this test fails on purpose, raise kKeyVersion.
TEST(Key, ValuesAreFixed) {
    uint8_t data[40];
    for (int i = 0; i < 40; ++i) data[i] = uint8_t(i * 7);
    uint16_t palette[256];
    for (int i = 0; i < 256; ++i) palette[i] = uint16_t(i * 129);
    const uint16_t rows[2] = {0, 2};
    const uint8_t runs[5] = {1, 3, 2, 2, 99};
    const auto cell = [](int x, int y) { return int16_t(x + 10 * y); };
    EXPECT_EQ(hash(data, 40, 1), 0x3aa913900616ef60ull);
    EXPECT_EQ(picture_key(4, 5, 8, data, 40, palette, true), 0x6a69209329331c12ull);
    const uint64_t scenery = scenery_key({6, 3, 10, 5, rows, runs}, 4, 4, 101, cell);
    EXPECT_EQ(scenery, 0xed5ba106a839451eull);
    const uint8_t other[5] = {1, 3, 2, 2, 7}; // behind the last run: not part of the mask
    EXPECT_EQ(scenery_key({6, 3, 10, 5, rows, other}, 4, 4, 101, cell), scenery);
    EXPECT_NE(scenery_key({6, 3, 10, 5, rows, runs}, 4, 4, 102, cell), scenery);
}
