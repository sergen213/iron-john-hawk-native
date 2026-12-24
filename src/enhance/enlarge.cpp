#include "enhance/enlarge.h"
#include "enhance/kernels.h"
#include "enhance/xbrz.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <numbers>

namespace ijh::enhance {
namespace {
constexpr int B = kBorder;
constexpr float kStep = 8.25f / 255;       // between neighbouring 5-bit colours
constexpr int kSmoothing = 3;              // radius of the filter against colour steps
constexpr float kShade = 0.15f * kStep, kTint = 0.5f * kStep; // what it may change: fine lines are one step darker than their surroundings
constexpr float kSharpness = 0.5f;         // of RCAS, 1 = all it can
constexpr int kSpread = 4;                 // how far sprite colours grow into transparent pixels; what the filters can reach

// A picture with B pixels around it.
template <class T> struct Padded {
    int w, h, stride;
    std::vector<T> data;
    Padded(int w_, int h_) : w(w_), h(h_), stride(w_ + 2 * B), data(size_t(stride) * size_t(h_ + 2 * B)) {}
    T* row(int y) { return data.data() + ptrdiff_t(y + B) * stride + B; }
    const T* row(int y) const { return data.data() + ptrdiff_t(y + B) * stride + B; }
};
using Pixels = Padded<uint32_t>;
using Mask = Padded<uint8_t>;
struct Colours {
    std::array<Padded<float>, 3> c;
    Colours(int w, int h) : c{Padded<float>(w, h), Padded<float>(w, h), Padded<float>(w, h)} {}
    Row3 row(int y, int x = 0) const { return {{c[0].row(y) + x, c[1].row(y) + x, c[2].row(y) + x}}; }
    Out3 out(int y, int x = 0) { return {{c[0].row(y) + x, c[1].row(y) + x, c[2].row(y) + x}}; }
};

// ---- source -----------------------------------------------------------------------------------------------------
Pixels surround(View s, std::span<const uint32_t> context) {
    Pixels p(s.w, s.h);
    if (context.size() == p.data.size()) std::ranges::copy(context, p.data.begin());
    for (int y = -B; y < s.h + B; ++y) {
        const uint32_t* from = s.pixels + ptrdiff_t(std::clamp(y, 0, s.h - 1)) * s.stride;
        uint32_t* to = p.row(y);
        const bool inside = y >= 0 && y < s.h;
        if (context.size() == p.data.size()) { if (inside) std::copy_n(from, s.w, to); continue; }
        for (int x = -B; x < 0; ++x) to[x] = from[0];
        std::copy_n(from, s.w, to);
        for (int x = s.w; x < s.w + B; ++x) to[x] = from[s.w - 1];
    }
    return p;
}

// Visible pixels keep their colour, the ones around them get the mean of their neighbours, ring by ring. `reach` tells the ring
// (0: visible, 255: none). Nothing of the colours that the file has under transparent pixels is left.
Pixels spread(View s, Mask& reach) {
    Pixels p(s.w, s.h);
    std::ranges::fill(reach.data, uint8_t(255));
    for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) {
        const uint32_t v = s.pixels[ptrdiff_t(y) * s.stride + x];
        if (v >> 24) { p.row(y)[x] = v | 0xff000000u; reach.row(y)[x] = 0; }
    }
    for (int ring = 1; ring <= kSpread; ++ring)
        for (int y = std::max(-ring, 1 - B); y < std::min(s.h + ring, s.h + B - 1); ++y) {
            uint32_t* to = p.row(y);
            uint8_t* r = reach.row(y);
            for (int x = -ring; x < s.w + ring; ++x) {
                if (r[x] != 255) continue;
                uint32_t sum[3] = {}, n = 0;
                for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                    if (reach.row(y + dy)[x + dx] >= ring) continue;
                    const uint32_t v = p.row(y + dy)[x + dx], weight = dx && dy ? 1 : 2;
                    for (int k = 0; k < 3; ++k) sum[k] += (v >> 8 * k & 255) * weight;
                    n += weight;
                }
                if (!n) continue;
                to[x] = (sum[0] + n / 2) / n | (sum[1] + n / 2) / n << 8 | (sum[2] + n / 2) / n << 16 | 0xff000000u;
                r[x] = uint8_t(ring);
            }
        }
    return p;
}

void unpack(const Pixels& p, Colours& to) {
    for (int y = -B; y < p.h + B; ++y) {
        const uint32_t* from = p.row(y);
        for (int k = 0; k < 3; ++k) { float* f = to.c[size_t(k)].row(y); for (int x = -B; x < p.w + B; ++x) f[x] = float(from[x] >> 8 * k & 255) / 255.f; }
    }
}

// The pictures were reduced to 5 bits per channel, which left patches and noise of wrong tint. The mean of the neighbours that
// differ by no more than one step brings the lost shades back; no channel moves further than the reduction can have moved it.
// Leaves the outermost kSmoothing pixels of the border unusable. `weight`: pixels that count, or null for all.
void smooth_steps(Colours& c, const Mask* visible) {
    const auto& k = kernels();
    const int w = c.c[0].w, h = c.c[0].h, x0 = kSmoothing - B, n = w + 2 * (B - kSmoothing);
    Colours sum(w, h);
    Padded<float> total(w, h), weight(w, h);
    if (!visible) std::ranges::fill(weight.data, 1.f);
    else std::ranges::transform(visible->data, weight.data.begin(), [](uint8_t r) { return r ? 0.f : 1.f; });
    for (int y = x0; y < h - x0; ++y) {
        for (int dy = -kSmoothing; dy <= kSmoothing; ++dy)
            for (int dx = -kSmoothing; dx <= kSmoothing; ++dx) {
                if (dx * dx + dy * dy > kSmoothing * kSmoothing + 1) continue;
                k.sigma_tap(c.row(y, x0), c.row(y + dy, x0 + dx), weight.row(y + dy) + x0 + dx, n, kStep * 1.1f, sum.out(y, x0), total.row(y) + x0);
            }
    }
    for (int y = x0; y < h - x0; ++y) k.sigma_end(c.row(y, x0), sum.row(y, x0), total.row(y) + x0, n, kShade, kTint, c.out(y, x0));
}

// ---- colours ----------------------------------------------------------------------------------------------------
void store(const Row3& row, int n, uint32_t* out) {
    const float *r = row.c[0], *g = row.c[1], *b = row.c[2];
    for (int x = 0; x < n; ++x)
        out[x] = uint32_t(int(r[x] * 255.f + 0.5f)) | uint32_t(int(g[x] * 255.f + 0.5f)) << 8 | uint32_t(int(b[x] * 255.f + 0.5f)) << 16 | 0xff000000u;
}

void lanczos(const Colours& c, int f, uint32_t* out) {
    const auto& k = kernels();
    const int w = c.c[0].w, h = c.c[0].h;
    std::array<std::array<float, 6>, 4> weights{};
    for (int p = 0; p < f; ++p) {
        const double at = (p + 0.5) / f - 0.5, frac = at - std::floor(at);
        double sum = 0, v[6];
        for (int t = 0; t < 6; ++t) {
            const double d = (t - 2 - frac) * std::numbers::pi;
            v[t] = std::abs(d) < 1e-9 ? 1 : 3 * std::sin(d) * std::sin(d / 3) / (d * d);
            sum += v[t];
        }
        for (int t = 0; t < 6; ++t) weights[size_t(p)][size_t(t)] = float(v[t] / sum);
    }
    // Rows first into a ring of six, then columns.
    const size_t out_w = size_t(w) * size_t(f);
    std::array<std::vector<float>, 6> ring[3];
    for (auto& channel : ring) for (auto& r : channel) r.resize(out_w);
    std::vector<float> phase(size_t(w), 0.f), line[3];
    for (auto& l : line) l.resize(out_w);
    const auto widen = [&](int y) {
        for (size_t ch = 0; ch < 3; ++ch) {
            const float* s = c.c[ch].row(y);
            float* to = ring[ch][size_t(y + 6) % 6].data();
            for (int p = 0; p < f; ++p) {
                const int base = 2 * p + 1 < f ? -1 : 0;
                const float* in[6];
                for (int t = 0; t < 6; ++t) in[t] = s + base + t - 2;
                k.lanczos(in, weights[size_t(p)].data(), w, phase.data());
                for (int x = 0; x < w; ++x) to[x * f + p] = phase[size_t(x)];
            }
        }
    };
    for (int y = -3; y < 2; ++y) widen(y);
    for (int y = 0; y < h; ++y) {
        // Phases above the centre use the rows y - 3 to y + 2, the others y - 2 to y + 3.
        bool wide = false;
        widen(y + 2);
        for (int p = 0; p < f; ++p) {
            const int base = 2 * p + 1 < f ? -1 : 0;
            if (!base && !wide) { widen(y + 3); wide = true; }
            for (size_t ch = 0; ch < 3; ++ch) {
                const float* in[6];
                for (int t = 0; t < 6; ++t) in[t] = ring[ch][size_t(y + base + t - 2 + 6) % 6].data();
                k.lanczos(in, weights[size_t(p)].data(), int(out_w), line[ch].data());
            }
            store({{line[0].data(), line[1].data(), line[2].data()}}, int(out_w), out + size_t(y * f + p) * out_w);
        }
    }
}

void edge_directed(const Colours& c, int f, uint32_t* out) {
    const auto& k = kernels();
    const int w = c.c[0].w, h = c.c[0].h, n = w + 2;
    Padded<float> luma(w, h);
    for (int y = 3 - B; y < h + B - 3; ++y) k.luma(c.row(y, 3 - B), w + 2 * (B - 3), luma.row(y) + 3 - B);
    const size_t out_w = size_t(w) * size_t(f);
    // Three finished rows with one source pixel left and right, for the sharpening.
    std::vector<float> ring[3][3], phase[3], line[3];
    for (auto& r : ring) for (auto& channel : r) channel.resize(size_t(n) * size_t(f));
    for (auto& p : phase) p.resize(size_t(n));
    for (auto& l : line) l.resize(out_w);
    const auto place = [&](int p, int& base) { const float at = (float(p) + 0.5f) / float(f) - 0.5f; base = at < 0 ? -1 : 0; return at - float(base); };
    const auto make = [&](int row) { // output row, from -1 to h * f
        const int y = (row + f) / f - 1, py = (row + f) % f;
        int by;
        const float fy = place(py, by);
        auto& to = ring[size_t(row + 3) % 3];
        for (int p = 0; p < f; ++p) {
            int bx;
            const float fx = place(p, bx);
            Row3 rows[4];
            const float* lumas[4];
            for (int t = 0; t < 4; ++t) { rows[t] = c.row(y + by + t - 1, bx - 1); lumas[t] = luma.row(y + by + t - 1) + bx - 1; }
            k.easu(rows, lumas, n, fx, fy, {{phase[0].data(), phase[1].data(), phase[2].data()}});
            for (size_t ch = 0; ch < 3; ++ch) for (int x = 0; x < n; ++x) to[ch][size_t(x * f + p)] = phase[ch][size_t(x)];
        }
    };
    const auto finished = [&](int row) { const auto& r = ring[size_t(row + 3) % 3]; return Row3{{r[0].data() + f, r[1].data() + f, r[2].data() + f}}; };
    make(-1);
    make(0);
    for (int row = 0; row < h * f; ++row) {
        make(row + 1);
        k.rcas(finished(row - 1), finished(row), finished(row + 1), int(out_w), kSharpness, {{line[0].data(), line[1].data(), line[2].data()}});
        store({{line[0].data(), line[1].data(), line[2].data()}}, int(out_w), out + size_t(row) * out_w);
    }
}

void blocks(const Pixels& p, int f, uint32_t* out) {
    const size_t out_w = size_t(p.w) * size_t(f);
    for (int y = 0; y < p.h; ++y) {
        uint32_t* to = out + size_t(y * f) * out_w;
        for (int x = 0; x < p.w; ++x) std::fill_n(to + x * f, f, p.row(y)[x] | 0xff000000u);
        for (int k = 1; k < f; ++k) std::copy_n(to, out_w, to + size_t(k) * out_w);
    }
}

// ---- contour ----------------------------------------------------------------------------------------------------
// Coverage 0 to 1 of every output pixel. The mask becomes a field with +-0.5 inside and outside, is smoothed a little, and every
// source pixel keeps its side, so that nothing thin disappears. The contour is where the field crosses zero; inside and
// outside are treated alike, which keeps the size.
// The least distance from zero at the centre of a source pixel. 0.25 is the value next to a straight edge, so it leaves the shape
// of the pixels (with cut corners) and thin lines their width; less lets the contour run straight through long steps.
constexpr float kKeep = 0.05f, kKeepAll = 0.25f;
void contour(View s, int f, float width, float loose, std::vector<float>& out) {
    const auto& k = kernels();
    const int w = s.w, h = s.h;
    Padded<float> mask(w, h), soft(w, h), field(w, h);
    std::ranges::fill(mask.data, -0.5f);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (s.pixels[ptrdiff_t(y) * s.stride + x] >> 24) mask.row(y)[x] = 0.5f;
    static constexpr float kernel[5] = {1 / 16.f, 4 / 16.f, 6 / 16.f, 4 / 16.f, 1 / 16.f};
    // Thin: in no 2 x 2 block of its own side.
    Mask thin(w, h);
    std::ranges::fill(thin.data, uint8_t(1));
    for (int y = -B; y < h + B - 1; ++y) for (int x = -B; x < w + B - 1; ++x) {
        const float *a = mask.row(y) + x, *b = mask.row(y + 1) + x;
        if (a[0] == a[1] && a[0] == b[0] && a[0] == b[1]) thin.row(y)[x] = thin.row(y)[x + 1] = thin.row(y + 1)[x] = thin.row(y + 1)[x + 1] = 0;
    }
    std::vector<float> line(size_t(w + 2 * B));
    for (int y = 2 - B; y < h + B - 2; ++y) {
        const float* in[5];
        for (int t = 0; t < 5; ++t) in[t] = mask.row(y + t - 2) - B;
        k.weighted(in, kernel, 5, w + 2 * B, line.data());
        for (int t = 0; t < 5; ++t) in[t] = line.data() + t;
        k.weighted(in, kernel, 5, w + 2 * B - 4, soft.row(y) + 2 - B);
    }
    for (int y = 3 - B; y < h + B - 3; ++y) {
        const float *side = mask.row(y), *up = soft.row(y - 1), *here = soft.row(y), *down = soft.row(y + 1);
        const uint8_t* t = thin.row(y);
        float* to = field.row(y);
        for (int x = 3 - B; x < w + B - 3; ++x) {
            float keep = t[x] ? kKeepAll : loose;
            if (t[x]) { // as far from zero as its neighbours on the other side, then the contour runs half way between
                float sum = 0, n = 0;
                for (const float v : {up[x], here[x - 1], here[x + 1], down[x]}) if (v * side[x] < 0) { sum += std::abs(v); ++n; }
                if (n > 0) keep = std::max(keep, sum / n);
            }
            to[x] = side[x] > 0 ? std::max(here[x], keep) : std::min(here[x], -keep);
        }
    }
    // Between the centres linear in both directions.
    const int n = w + 2;
    const size_t out_w = size_t(w) * size_t(f), wide = size_t(n) * size_t(f);
    std::vector<float> ring[3], phase(size_t(n), 0.f), columns(size_t(w + 4));
    for (auto& r : ring) r.resize(wide);
    const auto make = [&](int row) {
        const int y = (row + f) / f - 1, p = (row + f) % f;
        const float at = (float(p) + 0.5f) / float(f) - 0.5f;
        const int by = at < 0 ? -1 : 0;
        const float fy = at - float(by), wy[2] = {1 - fy, fy};
        const float* in[2] = {field.row(y + by) - 2, field.row(y + by + 1) - 2};
        k.weighted(in, wy, 2, w + 4, columns.data());
        float* to = ring[size_t(row + 3) % 3].data();
        for (int q = 0; q < f; ++q) {
            const float ax = (float(q) + 0.5f) / float(f) - 0.5f;
            const int bx = ax < 0 ? -1 : 0;
            const float fx = ax - float(bx), wx[2] = {1 - fx, fx};
            const float* sides[2] = {columns.data() + 1 + bx, columns.data() + 2 + bx};
            k.weighted(sides, wx, 2, n, phase.data());
            for (int x = 0; x < n; ++x) to[x * f + q] = phase[size_t(x)];
        }
    };
    out.resize(out_w * size_t(h) * size_t(f));
    make(-1);
    make(0);
    for (int row = 0; row < h * f; ++row) {
        make(row + 1);
        const auto line_of = [&](int r) { return ring[size_t(r + 3) % 3].data() + f; };
        k.coverage(line_of(row - 1), line_of(row), line_of(row + 1), int(out_w), width, out.data() + size_t(row) * out_w);
    }
}
} // namespace

std::vector<uint32_t> enlarge(View s, std::span<const uint32_t> context, int factor, Upscaler algorithm, Kind kind, bool soft_edges) {
    if (!s.pixels || s.w <= 0 || s.h <= 0 || factor < 1) return {};
    const int f = std::min(factor, 4);
    const size_t out_w = size_t(s.w) * size_t(f);
    std::vector<uint32_t> out(out_w * size_t(s.h) * size_t(f));
    const bool map = kind == Kind::Background || kind == Kind::Scenery;
    if (kind != Kind::Shadow) {
        Mask reach(s.w, s.h);
        Pixels p = map ? surround(s, context) : spread(s, reach);
        if (f == 1 || algorithm == Upscaler::Off) blocks(p, f, out.data());
        else {
            if (kind == Kind::Interface) xbrz(p.row(0), p.stride, s.w, s.h, f, out.data());
            else {
                Colours c(s.w, s.h);
                unpack(p, c);
                smooth_steps(c, map ? nullptr : &reach);
                if (algorithm == Upscaler::Smooth) lanczos(c, f, out.data());
                else if (algorithm == Upscaler::Sharp) edge_directed(c, f, out.data());
                else {
                    for (int y = kSmoothing - B; y < s.h + B - kSmoothing; ++y) store(c.row(y, kSmoothing - B), s.w + 2 * (B - kSmoothing), p.row(y) + kSmoothing - B);
                    xbrz(p.row(0), p.stride, s.w, s.h, f, out.data());
                }
            }
        }
    } else std::ranges::fill(out, 0xff000000u);
    if (kind == Kind::Background) return out;

    if (f == 1 || !soft_edges) {
        for (int y = 0; y < s.h * f; ++y) {
            const uint32_t* from = s.pixels + ptrdiff_t(y / f) * s.stride;
            uint32_t* to = out.data() + size_t(y) * out_w;
            for (int x = 0; x < s.w; ++x) if (!(from[x] >> 24)) for (int k = 0; k < f; ++k) to[x * f + k] &= 0xffffffu;
        }
    } else {
        std::vector<float> alpha;
        contour(s, f, kind == Kind::Shadow ? float(f) : 1.f, kind == Kind::Interface ? kKeepAll : kKeep, alpha);
        for (size_t i = 0; i < out.size(); ++i) out[i] = (out[i] & 0xffffffu) | uint32_t(int(alpha[i] * 255.f + 0.5f)) << 24;
    }
    // Keep colours one source pixel around the visible ones, for bilinear sampling; the rest only costs space.
    if (kind == Kind::Shadow) return out;
    for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) {
        bool near = false;
        for (int dy = -1; dy <= 1 && !near; ++dy) for (int dx = -1; dx <= 1 && !near; ++dx)
            near = y + dy >= 0 && y + dy < s.h && x + dx >= 0 && x + dx < s.w && s.pixels[ptrdiff_t(y + dy) * s.stride + x + dx] >> 24;
        if (!near) for (int k = 0; k < f; ++k) std::fill_n(out.data() + size_t(y * f + k) * out_w + x * f, f, 0u);
    }
    return out;
}
} // namespace ijh::enhance
