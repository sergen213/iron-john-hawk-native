// The rules, constants and blend patterns of this file are those of the xBRZ project (xbrz.cpp 1.8, by way of
// github.com/atheros/xbrzscale a2d8dce). The code is a rewrite for opaque pictures: colour distances are computed a row at a time.
//
// ****************************************************************************
// * This file is part of the xBRZ project. It is distributed under           *
// * GNU General Public License: https://www.gnu.org/licenses/gpl-3.0         *
// * Copyright (C) Zenju (zenju AT gmx DOT de) - All Rights Reserved          *
// ****************************************************************************
#include "enhance/xbrz.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <vector>

namespace ijh::enhance {
namespace {
constexpr float kEqual = 30, kCentre = 4, kDominant = 3.6f, kSteep = 2.2f;

inline float distance(float r, float g, float b) { // of differences, in YCbCr with the weights of BT.2020
    constexpr float kb = 0.0593f, kr = 0.2627f, kg = 1 - kb - kr;
    const float y = kr * r + kg * g + kb * b, cb = 0.5f / (1 - kb) * (b - y), cr = 0.5f / (1 - kr) * (r - y);
    return std::sqrt(y * y + cb * cb + cr * cr);
}
inline float distance(uint32_t a, uint32_t b) {
    const auto part = [&](int shift) { return float(int(a >> shift & 255) - int(b >> shift & 255)); };
    return distance(part(0), part(8), part(16));
}

// What the four corners between the pixels F G / J K say about each of them, two bits each: 1 blend, 2 blend for sure.
struct Corner { uint8_t f, g, j, k; };

struct Dot { uint8_t row, column, front, whole; }; // front / whole of the other colour
struct Patterns { std::span<const Dot> shallow, steep, both, diagonal, corner; };
constexpr Dot s2[] = {{1, 0, 1, 4}, {1, 1, 3, 4}}, t2[] = {{0, 1, 1, 4}, {1, 1, 3, 4}}, b2[] = {{1, 0, 1, 4}, {0, 1, 1, 4}, {1, 1, 5, 6}},
              d2[] = {{1, 1, 1, 2}}, c2[] = {{1, 1, 21, 100}};
constexpr Dot s3[] = {{2, 0, 1, 4}, {1, 2, 1, 4}, {2, 1, 3, 4}, {2, 2, 1, 1}}, t3[] = {{0, 2, 1, 4}, {2, 1, 1, 4}, {1, 2, 3, 4}, {2, 2, 1, 1}},
              b3[] = {{2, 0, 1, 4}, {0, 2, 1, 4}, {2, 1, 3, 4}, {1, 2, 3, 4}, {2, 2, 1, 1}}, d3[] = {{1, 2, 1, 8}, {2, 1, 1, 8}, {2, 2, 7, 8}},
              c3[] = {{2, 2, 45, 100}};
constexpr Dot s4[] = {{3, 0, 1, 4}, {2, 2, 1, 4}, {3, 1, 3, 4}, {2, 3, 3, 4}, {3, 2, 1, 1}, {3, 3, 1, 1}},
              t4[] = {{0, 3, 1, 4}, {2, 2, 1, 4}, {1, 3, 3, 4}, {3, 2, 3, 4}, {2, 3, 1, 1}, {3, 3, 1, 1}},
              b4[] = {{3, 1, 3, 4}, {1, 3, 3, 4}, {3, 0, 1, 4}, {0, 3, 1, 4}, {2, 2, 1, 3}, {3, 3, 1, 1}, {3, 2, 1, 1}, {2, 3, 1, 1}},
              d4[] = {{3, 2, 1, 2}, {2, 3, 1, 2}, {3, 3, 1, 1}}, c4[] = {{3, 3, 68, 100}, {3, 2, 9, 100}, {2, 3, 9, 100}};
constexpr std::array<Patterns, 3> kPatterns{{{s2, t2, b2, d2, c2}, {s3, t3, b3, d3, c3}, {s4, t4, b4, d4, c4}}};

uint32_t mix(uint32_t front, uint32_t back, uint32_t m, uint32_t n) {
    const auto part = [&](int shift) { return ((front >> shift & 255) * m + (back >> shift & 255) * (n - m)) / n << shift; };
    return part(0) | part(8) | part(16) | 0xff000000u;
}

// Works on the lower right corner of the pixel in the middle; the caller turns the neighbourhood.
//  a b c
//  d e f
//  g h i
const std::span<const Dot>* choose(const std::array<uint32_t, 9>& p, uint8_t info, const Patterns& patterns, uint32_t& colour) {
    const auto [a, b, c, d, e, f, g, h, i] = p;
    const auto equal = [](uint32_t x, uint32_t y) { return distance(x, y) < kEqual; };
    const int top_right = info >> 2 & 3, bottom_right = info >> 4 & 3, bottom_left = info >> 6 & 3;
    const bool line = bottom_right == 2
        || !((top_right && !equal(e, g)) || (bottom_left && !equal(e, c))                              // a pixel on its own
             || (!equal(e, i) && equal(g, h) && equal(h, i) && equal(i, f) && equal(f, c)));           // inside of an L
    colour = distance(e, f) <= distance(e, h) ? f : h;
    if (!line) return &patterns.corner;
    const float fg = distance(f, g), hc = distance(h, c);
    const bool shallow = kSteep * fg <= hc && e != g && d != g, steep = kSteep * hc <= fg && e != c && b != c;
    return shallow ? steep ? &patterns.both : &patterns.shallow : steep ? &patterns.steep : &patterns.diagonal;
}
} // namespace

void xbrz(const uint32_t* source, int stride, int w, int h, int factor, uint32_t* out) {
    const auto at = [&](int x, int y) { return source + ptrdiff_t(y) * stride + x; };
    // falling[x]: between (x, y) and (x + 1, y + 1); rising[x]: between (x + 1, y) and (x, y + 1); for x from -2 and y from -2
    const size_t span = size_t(w) + 4;
    struct Diagonals { std::vector<float> falling, rising; };
    std::array<Diagonals, 3> diagonals;
    for (auto& d : diagonals) { d.falling.resize(span); d.rising.resize(span); }
    const auto measure = [&](int y, Diagonals& d) {
        const uint32_t *up = at(-2, y), *down = at(-2, y + 1);
        const auto row = [&](const uint32_t* p, const uint32_t* q, float* to) {
            for (int x = 0; x < w + 3; ++x)
                to[x] = distance(float(int(p[x] & 255) - int(q[x] & 255)), float(int(p[x] >> 8 & 255) - int(q[x] >> 8 & 255)),
                                 float(int(p[x] >> 16 & 255) - int(q[x] >> 16 & 255)));
        };
        row(up, down + 1, d.falling.data());
        row(up + 1, down, d.rising.data());
    };
    measure(-2, diagonals[0]);
    measure(-1, diagonals[1]);
    std::vector<Corner> above(size_t(w) + 1), here(size_t(w) + 1); // at x + 1
    const Patterns& patterns = kPatterns[size_t(factor - 2)];
    static constexpr std::array<std::array<uint8_t, 9>, 4> turns{{{0, 1, 2, 3, 4, 5, 6, 7, 8}, {6, 3, 0, 7, 4, 1, 8, 5, 2}, {8, 7, 6, 5, 4, 3, 2, 1, 0}, {2, 5, 8, 1, 4, 7, 0, 3, 6}}};

    for (int y = -1; y < h; ++y) {
        measure(y + 1, diagonals[2]);
        const auto &[d0, d1, d2] = diagonals;
        const uint32_t *p = at(-1, y), *q = at(-1, y + 1);
        for (int n = 0; n <= w; ++n) { // F is at x = n - 1, index n + 1 in the diagonals
            const uint32_t f = p[n] & 0xffffff, g = p[n + 1] & 0xffffff, j = q[n] & 0xffffff, k = q[n + 1] & 0xffffff;
            Corner c{0, 0, 0, 0};
            if (!((f == g && j == k) || (f == j && g == k))) {
                const size_t m = size_t(n) + 1;
                const float jg = d1.rising[m - 1] + d0.rising[m] + d2.rising[m] + d1.rising[m + 1] + kCentre * d1.rising[m];
                const float fk = d1.falling[m - 1] + d2.falling[m] + d0.falling[m] + d1.falling[m + 1] + kCentre * d1.falling[m];
                if (jg < fk) {
                    const uint8_t v = kDominant * jg < fk ? 2 : 1;
                    if (f != g && f != j) c.f = v;
                    if (k != j && k != g) c.k = v;
                } else if (fk < jg) {
                    const uint8_t v = kDominant * fk < jg ? 2 : 1;
                    if (j != f && j != k) c.j = v;
                    if (g != f && g != k) c.g = v;
                }
            }
            here[size_t(n)] = c;
        }
        if (y >= 0) {
            uint32_t* const block_row = out + ptrdiff_t(y) * factor * w * factor;
            for (int x = 0; x < w; ++x) {
                uint32_t* const block = block_row + x * factor;
                const uint32_t* const m = at(x, y);
                for (int r = 0; r < factor; ++r) std::fill_n(block + r * w * factor, factor, *m | 0xff000000u);
                const size_t n = size_t(x) + 1;
                uint8_t info = uint8_t(above[n - 1].k | above[n].j << 2 | here[n].f << 4 | here[n - 1].g << 6);
                if (!info) continue;
                std::array<uint32_t, 9> area;
                for (int k = 0; k < 9; ++k) area[size_t(k)] = m[(k / 3 - 1) * stride + k % 3 - 1] & 0xffffff;
                for (size_t turn = 0; turn < 4; ++turn, info = uint8_t(info << 2 | info >> 6)) {
                    if (!(info >> 4 & 3)) continue;
                    std::array<uint32_t, 9> turned;
                    for (size_t k = 0; k < 9; ++k) turned[k] = area[turns[turn][k]];
                    uint32_t colour = 0;
                    for (const Dot& dot : *choose(turned, info, patterns, colour)) {
                        int r = dot.row, c = dot.column;
                        for (size_t k = 0; k < turn; ++k) { const int old = r; r = factor - 1 - c; c = old; }
                        uint32_t& to = block[r * w * factor + c];
                        to = mix(colour, to, dot.front, dot.whole);
                    }
                }
            }
        }
        std::swap(above, here);
        std::swap(diagonals[0], diagonals[1]);
        std::swap(diagonals[1], diagonals[2]);
    }
}
} // namespace ijh::enhance
