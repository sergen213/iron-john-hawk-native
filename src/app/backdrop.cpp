#include "app/backdrop.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace ijh::app {
namespace {
using Colour = std::array<float, 3>;

// Two passes over a window of five cells, which is close to a Gaussian.
void soften(std::vector<Colour>& cells, int w, int h) {
    std::vector<Colour> from(cells.size());
    for (int pass = 0; pass < 4; ++pass) {
        const int dx = pass % 2 ? 0 : 1, dy = 1 - dx;
        from.swap(cells);
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            Colour sum{};
            for (int i = -2; i <= 2; ++i) {
                const Colour& c = from[size_t(std::clamp(y + i * dy, 0, h - 1) * w + std::clamp(x + i * dx, 0, w - 1))];
                for (size_t k = 0; k < 3; ++k) sum[k] += c[k] / 5;
            }
            cells[size_t(y * w + x)] = sum;
        }
    }
}
double mirror(double v, double size) { // into 0..size
    v = std::fmod(std::abs(v), 2 * size);
    return v > size ? 2 * size - v : v;
}
} // namespace

Backdrop make_backdrop(const uint16_t* page, int stride, int w, int h, double around_w, double around_h) {
    const int cw = w / kBackdropCell, ch = h / kBackdropCell;
    if (cw <= 0 || ch <= 0 || around_w <= 0 || around_h <= 0) return {};
    std::vector<Colour> cells(size_t(cw * ch));
    constexpr float n = kBackdropCell * kBackdropCell;
    for (int y = 0; y < ch * kBackdropCell; ++y) for (int x = 0; x < cw * kBackdropCell; ++x) {
        const uint16_t v = page[y * stride + x];
        Colour& c = cells[size_t(y / kBackdropCell * cw + x / kBackdropCell)];
        c[0] += float(v >> 11) * (255.f / 31) / n; c[1] += float(v >> 5 & 63) * (255.f / 63) / n; c[2] += float(v & 31) * (255.f / 31) / n;
    }
    soften(cells, cw, ch);

    Backdrop b;
    b.w = std::max(1, int(std::ceil(around_w / kBackdropCell))); b.h = std::max(1, int(std::ceil(around_h / kBackdropCell)));
    b.pixels.resize(size_t(b.w) * size_t(b.h));
    for (int y = 0; y < b.h; ++y) for (int x = 0; x < b.w; ++x) {
        const double gx = (x + 0.5) * around_w / b.w - (around_w - w) / 2, gy = (y + 0.5) * around_h / b.h - (around_h - h) / 2;
        const double cx = std::clamp(mirror(gx, w) / kBackdropCell - 0.5, 0.0, cw - 1.0), cy = std::clamp(mirror(gy, h) / kBackdropCell - 0.5, 0.0, ch - 1.0);
        const int x0 = int(cx), y0 = int(cy), x1 = std::min(x0 + 1, cw - 1), y1 = std::min(y0 + 1, ch - 1);
        const float fx = float(cx - x0), fy = float(cy - y0);
        const double away = std::max({0.0, -gx, gx - w, -gy, gy - h});       // from the page
        const float light = float(0.3 + 0.7 * std::exp(-away / 140));
        uint32_t out = 0xff000000;
        for (size_t k = 0; k < 3; ++k) {
            const auto at = [&](int i, int j) { return cells[size_t(j * cw + i)][k]; };
            const float v = (at(x0, y0) * (1 - fx) + at(x1, y0) * fx) * (1 - fy) + (at(x0, y1) * (1 - fx) + at(x1, y1) * fx) * fy;
            out |= uint32_t(std::lround(std::clamp(v * light, 0.f, 255.f))) << (8 * k);
        }
        b.pixels[size_t(y * b.w + x)] = out;
    }
    return b;
}
} // namespace ijh::app
