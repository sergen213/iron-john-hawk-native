// Included by kernels_base.cpp and kernels_avx2.cpp, which define KERNELS. Only static functions and built-ins in here: a
// shared inline function compiled for AVX2 could be picked by the linker for everybody.
//
// easu() and rcas() are written after AMD FidelityFX Super Resolution 1.0 (ffx_fsr1.h, v1.20210629):
//
// Copyright (c) 2021 Advanced Micro Devices, Inc. All rights reserved.
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation
// files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy,
// modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
// Software is furnished to do so, subject to the following conditions:
// The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
// WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
// COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
// ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
#include "enhance/kernels.h"

namespace ijh::enhance {
namespace {
#define INLINE __attribute__((always_inline)) static inline
#if defined(__clang__)
#define VECTOR _Pragma("clang loop vectorize(enable) interleave(disable)")
#else
#define VECTOR _Pragma("GCC ivdep")
#endif

INLINE float lower(float a, float b) { return a < b ? a : b; }
INLINE float upper(float a, float b) { return a > b ? a : b; }
INLINE float limit(float v, float lo, float hi) { return lower(upper(v, lo), hi); }
INLINE float magnitude(float v) { return __builtin_fabsf(v); }
INLINE float root(float v) { return __builtin_sqrtf(v); }

void luma(Row3 in, int n, float* __restrict out) {
    const float *r = in.c[0], *g = in.c[1], *b = in.c[2];
    VECTOR for (int x = 0; x < n; ++x) out[x] = r[x] * 0.5f + g[x] + b[x] * 0.5f;
}

struct Edge { float x, y, length; };
// One of the four pixels around the place, with its neighbours in a cross.
INLINE void add_edge(Edge& e, float w, float up, float left, float centre, float right, float down) {
    const float dx = right - left, dy = down - up;
    const float mx = upper(magnitude(right - centre), magnitude(centre - left)), my = upper(magnitude(down - centre), magnitude(centre - up));
    // 1e-6 stands for "flat": the quotient is then 0, because dx is 0 as well.
    const float lx = lower(magnitude(dx) / upper(mx, 1e-6f), 1.f), ly = lower(magnitude(dy) / upper(my, 1e-6f), 1.f);
    e.x += dx * w; e.y += dy * w;
    e.length += (lx * lx + ly * ly) * w;
}
struct Shape { float x, y, along, across, lobe, clip; };
INLINE float tap(const Shape& s, float dx, float dy) {
    const float u = (dx * s.x + dy * s.y) * s.along, v = (dy * s.x - dx * s.y) * s.across;
    const float d = lower(u * u + v * v, s.clip);
    float b = 0.4f * d - 1.f, a = s.lobe * d - 1.f;
    b *= b; a *= a;
    return (25.f / 16.f * b - (25.f / 16.f - 1.f)) * a;
}

void easu(const Row3 rows[4], const float* const luma[4], int n, float fx, float fy, Out3 out) {
    const float *l0 = luma[0], *l1 = luma[1], *l2 = luma[2], *l3 = luma[3];
    const float *r0 = rows[0].c[0], *r1 = rows[1].c[0], *r2 = rows[2].c[0], *r3 = rows[3].c[0];
    const float *g0 = rows[0].c[1], *g1 = rows[1].c[1], *g2 = rows[2].c[1], *g3 = rows[3].c[1];
    const float *b0 = rows[0].c[2], *b1 = rows[1].c[2], *b2 = rows[2].c[2], *b3 = rows[3].c[2];
    float *__restrict red = out.c[0], *__restrict green = out.c[1], *__restrict blue = out.c[2];
    const float ws = (1 - fx) * (1 - fy), wt = fx * (1 - fy), wu = (1 - fx) * fy, wv = fx * fy;
    VECTOR for (int x = 0; x < n; ++x) {
        Edge e{0, 0, 0};
        add_edge(e, ws, l0[x], l1[x - 1], l1[x], l1[x + 1], l2[x]);
        add_edge(e, wt, l0[x + 1], l1[x], l1[x + 1], l1[x + 2], l2[x + 1]);
        add_edge(e, wu, l1[x], l2[x - 1], l2[x], l2[x + 1], l3[x]);
        add_edge(e, wv, l1[x + 1], l2[x], l2[x + 1], l2[x + 2], l3[x + 1]);
        const float square = e.x * e.x + e.y * e.y;
        const bool flat = square < 1.f / 32768.f;
        const float scale = 1.f / root(flat ? 1.f : square);
        Shape s;
        s.x = flat ? 1.f : e.x * scale; s.y = flat ? 0.f : e.y * scale;
        float length = e.length * 0.5f;
        length *= length;
        const float stretch = 1.f / upper(magnitude(s.x), magnitude(s.y));
        s.along = 1.f + (stretch - 1.f) * length;
        s.across = 1.f - 0.5f * length;
        s.lobe = 0.5f - 0.29f * length;
        s.clip = 1.f / s.lobe;
        const float wb = tap(s, 0 - fx, -1 - fy), wc = tap(s, 1 - fx, -1 - fy);
        const float we = tap(s, -1 - fx, 0 - fy), wf = tap(s, 0 - fx, 0 - fy), wg = tap(s, 1 - fx, 0 - fy), wh = tap(s, 2 - fx, 0 - fy);
        const float wi = tap(s, -1 - fx, 1 - fy), wj = tap(s, 0 - fx, 1 - fy), wk = tap(s, 1 - fx, 1 - fy), wl = tap(s, 2 - fx, 1 - fy);
        const float wn = tap(s, 0 - fx, 2 - fy), wo = tap(s, 1 - fx, 2 - fy);
        const float norm = 1.f / (wb + wc + we + wf + wg + wh + wi + wj + wk + wl + wn + wo);
#define CHANNEL(to, p0, p1, p2, p3) { \
        const float sum = p0[x] * wb + p0[x + 1] * wc + p1[x - 1] * we + p1[x] * wf + p1[x + 1] * wg + p1[x + 2] * wh \
                        + p2[x - 1] * wi + p2[x] * wj + p2[x + 1] * wk + p2[x + 2] * wl + p3[x] * wn + p3[x + 1] * wo; \
        const float lo = lower(lower(p1[x], p1[x + 1]), lower(p2[x], p2[x + 1])), hi = upper(upper(p1[x], p1[x + 1]), upper(p2[x], p2[x + 1])); \
        to[x] = limit(sum * norm, lo, hi); }
        CHANNEL(red, r0, r1, r2, r3) CHANNEL(green, g0, g1, g2, g3) CHANNEL(blue, b0, b1, b2, b3)
#undef CHANNEL
    }
}

INLINE float strongest(float up, float left, float centre, float right, float down) {
    const float lo = lower(lower(up, left), lower(right, down)), hi = upper(upper(up, left), upper(right, down));
    const float down_limit = lower(lo, centre) / upper(4.f * hi, 1e-6f), up_limit = (1.f - upper(hi, centre)) / lower(4.f * lo - 4.f, -1e-6f);
    return upper(-down_limit, up_limit);
}
INLINE float sharpen(float up, float left, float centre, float right, float down, float lobe) {
    const float lo = lower(centre, lower(lower(up, left), lower(right, down))), hi = upper(centre, upper(upper(up, left), upper(right, down)));
    return limit((lobe * (up + left + right + down) + centre) / (4.f * lobe + 1.f), lo, hi);
}
void rcas(Row3 above, Row3 middle, Row3 below, int n, float sharpness, Out3 out) {
    const float *ra = above.c[0], *rm = middle.c[0], *rb = below.c[0], *ga = above.c[1], *gm = middle.c[1], *gb = below.c[1];
    const float *ba = above.c[2], *bm = middle.c[2], *bb = below.c[2];
    float *__restrict red = out.c[0], *__restrict green = out.c[1], *__restrict blue = out.c[2];
    VECTOR for (int x = 0; x < n; ++x) {
        const float r = strongest(ra[x], rm[x - 1], rm[x], rm[x + 1], rb[x]), g = strongest(ga[x], gm[x - 1], gm[x], gm[x + 1], gb[x]);
        const float b = strongest(ba[x], bm[x - 1], bm[x], bm[x + 1], bb[x]);
        const float lobe = upper(-0.1875f, lower(upper(r, upper(g, b)), 0.f)) * sharpness;
        red[x] = sharpen(ra[x], rm[x - 1], rm[x], rm[x + 1], rb[x], lobe);
        green[x] = sharpen(ga[x], gm[x - 1], gm[x], gm[x + 1], gb[x], lobe);
        blue[x] = sharpen(ba[x], bm[x - 1], bm[x], bm[x + 1], bb[x], lobe);
    }
}

void lanczos(const float* const in[6], const float w[6], int n, float* __restrict out) {
    const float *a = in[0], *b = in[1], *c = in[2], *d = in[3], *e = in[4], *f = in[5];
    const float wa = w[0], wb = w[1], wc = w[2], wd = w[3], we = w[4], wf = w[5];
    VECTOR for (int x = 0; x < n; ++x)
        out[x] = limit(a[x] * wa + b[x] * wb + c[x] * wc + d[x] * wd + e[x] * we + f[x] * wf, lower(c[x], d[x]), upper(c[x], d[x]));
}

void sigma_tap(Row3 centre, Row3 other, const float* weight, int n, float reach, Out3 sum, float* __restrict total) {
    const float *r = centre.c[0], *g = centre.c[1], *b = centre.c[2], *or_ = other.c[0], *og = other.c[1], *ob = other.c[2];
    float *__restrict sr = sum.c[0], *__restrict sg = sum.c[1], *__restrict sb = sum.c[2];
    VECTOR for (int x = 0; x < n; ++x) {
        const float d = upper(magnitude(or_[x] - r[x]), upper(magnitude(og[x] - g[x]), magnitude(ob[x] - b[x])));
        const float w = d < reach ? weight[x] : 0.f;
        sr[x] += or_[x] * w; sg[x] += og[x] * w; sb[x] += ob[x] * w;
        total[x] += w;
    }
}
void sigma_end(Row3 centre, Row3 sum, const float* total, int n, float shade, float tint, Out3 out) {
    const float *cr = centre.c[0], *cg = centre.c[1], *cb = centre.c[2], *sr = sum.c[0], *sg = sum.c[1], *sb = sum.c[2];
    float *__restrict red = out.c[0], *__restrict green = out.c[1], *__restrict blue = out.c[2];
    VECTOR for (int x = 0; x < n; ++x) {
        const float scale = total[x] > 0.f ? 1.f / upper(total[x], 1e-6f) : 0.f, keep = total[x] > 0.f ? 0.f : 1.f;
        const float r = limit(sr[x] * scale + cr[x] * keep - cr[x], -tint, tint), g = limit(sg[x] * scale + cg[x] * keep - cg[x], -tint, tint);
        const float b = limit(sb[x] * scale + cb[x] * keep - cb[x], -tint, tint);
        const float y = 0.25f * r + 0.5f * g + 0.25f * b, back = limit(y, -shade, shade) - y;
        red[x] = limit(cr[x] + r + back, 0.f, 1.f); green[x] = limit(cg[x] + g + back, 0.f, 1.f); blue[x] = limit(cb[x] + b + back, 0.f, 1.f);
    }
}

void weighted(const float* const* in, const float* weight, int taps, int n, float* __restrict out) {
    { const float* p = in[0]; const float w = weight[0]; VECTOR for (int x = 0; x < n; ++x) out[x] = p[x] * w; }
    for (int t = 1; t < taps; ++t) { const float* p = in[t]; const float w = weight[t]; VECTOR for (int x = 0; x < n; ++x) out[x] += p[x] * w; }
}

void coverage(const float* above, const float* middle, const float* below, int n, float width, float* __restrict out) {
    VECTOR for (int x = 0; x < n; ++x) {
        const float dx = (middle[x + 1] - middle[x - 1]) * 0.5f, dy = (below[x] - above[x]) * 0.5f;
        out[x] = limit(0.5f + middle[x] / (upper(root(dx * dx + dy * dy), 1e-6f) * width), 0.f, 1.f);
    }
}
#undef VECTOR
#undef INLINE
} // namespace

extern const Kernels KERNELS;
const Kernels KERNELS{easu, luma, rcas, lanczos, sigma_tap, sigma_end, weighted, coverage};
} // namespace ijh::enhance
