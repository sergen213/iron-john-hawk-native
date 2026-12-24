#pragma once
#include "enhance/cache.h"
#include <cmath>
#include <filesystem>
#include <functional>
#include <gtest/gtest.h>
#include <random>
#include <unistd.h>

namespace test {
using namespace ijh;
using namespace ijh::enhance;

struct Canvas {
    int w, h;
    std::vector<uint32_t> pixels;
    Canvas(int w_, int h_, uint32_t v = 0) : w(w_), h(h_), pixels(size_t(w_) * size_t(h_), v) {}
    uint32_t& at(int x, int y) { return pixels[size_t(y) * size_t(w) + size_t(x)]; }
    uint32_t at(int x, int y) const { return pixels[size_t(y) * size_t(w) + size_t(x)]; }
    View view() const { return {pixels.data(), w, h, w}; }
};
inline uint32_t rgb(int r, int g, int b) { return uint32_t(r) | uint32_t(g) << 8 | uint32_t(b) << 16 | 0xff000000u; }
inline int channel(uint32_t v, int k) { return int(v >> 8 * k & 255); }
inline int alpha(uint32_t v) { return int(v >> 24); }

// Something like a painting: soft shapes, a few hard edges and noise, in the 32 steps of the game's colours.
inline Canvas painting(int w, int h, unsigned seed = 1) {
    std::mt19937 random(seed);
    Canvas c(w, h);
    const auto step = [](double v) { const int s = std::clamp(int(v / 8), 0, 31); return s << 3 | s >> 2; };
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        double v = 120 + 60 * std::sin(x * 0.21 + y * 0.07) + 30 * std::cos(y * 0.33) + double(random() % 20);
        if ((x * 3 + y * 2) % 97 < 23) v *= 0.4;
        c.at(x, y) = rgb(step(v), step(v * 0.8 + 20), step(230 - v));
    }
    return c;
}
inline std::vector<uint32_t> surroundings(const Canvas& map, int x0, int y0, int w, int h) {
    std::vector<uint32_t> out;
    for (int y = -kBorder; y < h + kBorder; ++y) for (int x = -kBorder; x < w + kBorder; ++x)
        out.push_back(map.at(std::clamp(x0 + x, 0, map.w - 1), std::clamp(y0 + y, 0, map.h - 1)));
    return out;
}
inline Canvas cut(const Canvas& map, int x0, int y0, int w, int h) {
    Canvas c(w, h);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) c.at(x, y) = map.at(x0 + x, y0 + y);
    return c;
}
inline Canvas big(const Canvas& c, int factor, Upscaler a, Kind k, bool soft = true, std::span<const uint32_t> context = {}) {
    Canvas out(c.w * factor, c.h * factor);
    out.pixels = enlarge(c.view(), context, factor, a, k, soft);
    EXPECT_EQ(out.pixels.size(), size_t(out.w) * size_t(out.h));
    return out;
}
// A coloured shape on nothing.
inline Canvas shape(int w, int h, const std::function<bool(double, double)>& inside, uint32_t hidden = 0) {
    Canvas c = painting(w, h, 7);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (!inside(x + 0.5, y + 0.5)) c.at(x, y) = hidden & 0xffffff;
    return c;
}
inline double area(const Canvas& c) { double sum = 0; for (const uint32_t v : c.pixels) sum += alpha(v) / 255.0; return sum; }

struct Folder {
    std::filesystem::path path;
    Folder() { std::string t = (std::filesystem::temp_directory_path() / "ijh-enhance-XXXXXX").string(); path = ::mkdtemp(t.data()); }
    ~Folder() { std::error_code ec; std::filesystem::remove_all(path, ec); }
};
} // namespace test
