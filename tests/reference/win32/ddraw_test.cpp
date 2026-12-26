#include "reference/win32/fixture.h"
#include "reference/win32/pixels.h"
#include <chrono>
#include <random>

using namespace ijh::test;
namespace {
using ijh::win32::WinRect;
// Offsets of the methods, as in the interface.
enum : uint32_t { Release = 0x08, CreateSurface = 0x18, GetDisplayMode = 0x30, SetDisplayMode = 0x54 };                       // IDirectDraw2
enum : uint32_t { Blt = 0x14, BltFast = 0x1c, Flip = 0x2c, GetAttachedSurface = 0x30, GetPixelFormat = 0x54, GetSurfaceDesc = 0x58, Lock = 0x64, SetColorKey = 0x74, Unlock = 0x80 };
enum : size_t { Size, Flags, Height, Width, Pitch, BackBuffers, Pixels = 9, FormatBits = 21, Red, Green, Blue, Caps = 26, kDescWords = 31 }; // words of the descriptor
constexpr uint32_t kColorFill = 0x400, kSourceKey = 0x8000, kEffects = 0x800;
struct Sized : Block { explicit Sized(uint32_t bytes) : Block(bytes) { as() = bytes; } };

class DirectDraw : public Win32 {
protected:
    static addr create() {
        const Block clsid(16), out(4);
        clsid.as() = 0xd7b70ee0;
        EXPECT_EQ(import("ole32", "CoCreateInstance", {clsid, 0, 1, clsid, out}), 0u);
        return out.as();
    }
    static addr surface(addr draw, uint32_t w, uint32_t h) {
        const Sized d(kDescWords * 4);
        const Block out(4);
        d.as(Flags) = 1 | 2 | 4; d.as(Width) = w; d.as(Height) = h; d.as(Caps) = 0x840;
        EXPECT_EQ(method(draw, CreateSurface, {d, out, 0}), 0u);
        return out.as();
    }
    static addr chain(addr draw) {
        const Sized d(kDescWords * 4);
        const Block out(4);
        d.as(Flags) = 1 | 0x20; d.as(Caps) = 0x218; d.as(BackBuffers) = 1;
        EXPECT_EQ(method(draw, CreateSurface, {d, out, 0}), 0u);
        return out.as();
    }
    static addr back_of(addr front) {
        const Block caps(4), out(4);
        caps.as() = 4;
        EXPECT_EQ(method(front, GetAttachedSurface, {caps, out}), 0u);
        method(out.as(), Release);                                    // the chain keeps it
        return out.as();
    }
    static uint16_t* lock(addr s, uint32_t* pitch = nullptr) {
        const Sized d(108);
        EXPECT_EQ(method(s, Lock, {0, d, 0, 0}), 0u);
        if (pitch) *pitch = d.as(Pitch);
        EXPECT_EQ(method(s, Unlock, {0}), 0u);
        return ptr<uint16_t>(d.as(Pixels));                           // fixed, so it may be used without the lock
    }
    static void fill(addr s, uint16_t v) { const Block fx(100); fx.as(20) = v; EXPECT_EQ(method(s, Blt, {0, 0, 0, kColorFill, fx}), 0u); }
};
} // namespace

TEST_F(DirectDraw, PitchIsTheWidth) { // the program computes rows from the width of the screen
    on_guest([] {
        const addr draw = create();
        for (const auto& [w, h] : {std::pair{640u, 400u}, {848u, 400u}, {1424u, 400u}}) {
            ASSERT_EQ(method(draw, SetDisplayMode, {w, h, 16, 0, 0}), 0u);
            const Sized mode(108);
            method(draw, GetDisplayMode, {mode});
            EXPECT_EQ(mode.as(Width), w); EXPECT_EQ(mode.as(Height), h); EXPECT_EQ(mode.as(FormatBits), 16u);
            EXPECT_EQ(mode.as(Red), 0xf800u); EXPECT_EQ(mode.as(Green), 0x07e0u); EXPECT_EQ(mode.as(Blue), 0x001fu);
            const addr front = chain(draw), small = surface(draw, 33, 21);
            uint32_t pitch = 0;
            lock(front, &pitch); EXPECT_EQ(pitch, w * 2);
            lock(back_of(front), &pitch); EXPECT_EQ(pitch, w * 2);
            lock(small, &pitch); EXPECT_EQ(pitch, 66u);
            method(small, Release); method(front, Release);
        }
        EXPECT_NE(method(draw, SetDisplayMode, {640, 400, 8, 0, 0}), 0u);
        method(draw, Release);
    });
}
TEST_F(DirectDraw, LockedPartAndDescriptorSizes) {
    on_guest([] {
        const addr draw = create(), s = surface(draw, 40, 30);
        const uint16_t* whole = lock(s);
        const Block area(sizeof(WinRect));
        area.as<WinRect>() = {5, 7, 20, 20};
        for (const uint32_t bytes : {108u, 124u}) { // both versions of the structure; nothing behind it may change
            const Block d(140);
            std::memset(ptr(d), 0xee, 140);
            d.as() = bytes;
            ASSERT_EQ(method(s, Lock, {area, d, 0, 0}), 0u);
            EXPECT_EQ(d.as(Pixels), to_guest(whole + 7 * 40 + 5));
            EXPECT_EQ(d.as(), bytes); EXPECT_EQ(d.as(bytes / 4), 0xeeeeeeeeu);
        }
        method(s, Release); method(draw, Release);
    });
}
TEST_F(DirectDraw, FlipShowsTheBackBuffer) {
    on_guest([] {
        const addr draw = create();
        method(draw, SetDisplayMode, {640, 400, 16, 0, 0});
        const addr front = chain(draw), back = back_of(front);
        const uint16_t *a = lock(front), *b = lock(back);
        shown_host.shown.clear();
        fill(back, 0x1234);
        lock(back);
        EXPECT_TRUE(shown_host.shown.empty()) << "drawing in the back must not show";
        EXPECT_EQ(ijh::host::back_buffer().pixels, reinterpret_cast<const uint8_t*>(b));
        ASSERT_EQ(method(front, Flip, {0, 1}), 0u);
        ASSERT_EQ(shown_host.shown.size(), 1u);
        EXPECT_EQ(shown_host.shown[0].width, 640); EXPECT_EQ(shown_host.shown[0].height, 400);
        EXPECT_TRUE(std::ranges::all_of(shown_host.shown[0].pixels, [](uint16_t v) { return v == 0x1234; }));
        EXPECT_EQ(lock(back), a); EXPECT_EQ(lock(front), b);          // the two change places
        EXPECT_EQ(ijh::host::back_buffer().pixels, reinterpret_cast<const uint8_t*>(a));
        shown_host.shown.clear();
        fill(front, 0x4321);                                          // drawing in the front shows at once
        ASSERT_EQ(shown_host.shown.size(), 1u); EXPECT_EQ(shown_host.shown[0].pixels[0], 0x4321);
        method(front, Release); method(draw, Release);
        EXPECT_EQ(ijh::host::back_buffer().pixels, nullptr);
    });
}
TEST_F(DirectDraw, FlipsKeepTheMonitorsPace) { // only the lower limit: a busy machine may always be slower
    on_guest([] {
        const addr draw = create();
        method(draw, SetDisplayMode, {640, 400, 16, 0, 0});
        const addr front = chain(draw);
        method(front, Flip, {0, 1});
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < 35; ++i) method(front, Flip, {0, 1});
        EXPECT_GE(std::chrono::steady_clock::now() - start, std::chrono::milliseconds(485)); // 34 full pictures of a 70 Hz monitor
        method(front, Release); method(draw, Release);
    });
}
TEST_F(DirectDraw, BlitsKeysMirrorsAndClips) {
    on_guest([] {
        const addr draw = create(), from = surface(draw, 16, 8), to = surface(draw, 32, 32);
        uint16_t *source = lock(from), *target = lock(to);
        std::mt19937 random(3);
        for (int i = 0; i < 16 * 8; ++i) source[i] = uint16_t(random() % 5 == 0 ? 0x07e0 : random());
        const Block key(8);
        key.as(0) = key.as(1) = 0x07e0;
        const Block area(sizeof(WinRect)), fx(100);
        area.as<WinRect>() = {28, 30, 44, 38};                        // hangs out at the right and at the bottom
        fill(to, 0x5555);
        EXPECT_NE(method(to, Blt, {area, from, 0, kSourceKey, 0}), 0u) << "no key is set yet";
        ASSERT_EQ(method(from, SetColorKey, {8, key}), 0u);
        ASSERT_EQ(method(to, Blt, {area, from, 0, kSourceKey, 0}), 0u);
        for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) {
            uint16_t want = 0x5555;
            if (x >= 28 && y >= 30 && source[(y - 30) * 16 + x - 28] != 0x07e0) want = source[(y - 30) * 16 + x - 28];
            ASSERT_EQ(target[y * 32 + x], want) << x << "," << y;
        }
        area.as<WinRect>() = {4, 4, 20, 12};
        fx.as(1) = 2;                                                 // left to right
        ASSERT_EQ(method(to, Blt, {area, from, 0, kEffects, fx}), 0u);
        for (int y = 0; y < 8; ++y) for (int x = 0; x < 16; ++x) ASSERT_EQ(target[(y + 4) * 32 + x + 4], source[y * 16 + 15 - x]);
        area.as<WinRect>() = {0, 0, 32, 16};
        ASSERT_EQ(method(to, Blt, {area, from, 0, 0, 0}), 0u);        // twice as large
        for (int y = 0; y < 16; ++y) for (int x = 0; x < 32; ++x) ASSERT_EQ(target[y * 32 + x], source[y / 2 * 16 + x / 2]);
        area.as<WinRect>() = {3, 2, 9, 6};
        ASSERT_EQ(method(to, BltFast, {10, 20, from, area, 0}), 0u);
        for (int y = 0; y < 4; ++y) for (int x = 0; x < 6; ++x) ASSERT_EQ(target[(20 + y) * 32 + 10 + x], source[(y + 2) * 16 + x + 3]);
        area.as<WinRect>() = {9, 6, 3, 2};
        EXPECT_NE(method(to, Blt, {area, from, 0, 0, 0}), 0u);
        for (const addr s : {from, to, draw}) method(s, Release);
    });
}
TEST_F(DirectDraw, ReleasedSurfacesGiveTheirMemoryBack) {
    on_guest([] {
        const addr draw = create();
        method(draw, SetDisplayMode, {640, 400, 16, 0, 0});
        const auto places = [&] {
            const addr front = chain(draw), large = surface(draw, 1424, 900);
            const std::array all{to_guest(lock(front)), to_guest(lock(back_of(front))), to_guest(lock(large))};
            method(front, Flip, {0, 1});
            method(large, Release); method(front, Release);
            return all;
        };
        addr low = ~0u, high = 0;
        for (int i = 0; i < 40; ++i) for (const addr a : places()) { low = std::min(low, a); high = std::max(high, a); }
        EXPECT_LT(high - low, 12u << 20) << "forty times 3.5 MiB";    // the same places again and again
        method(draw, Release);
    });
}
TEST_F(DirectDraw, NewerInterfaceTakesTheSurfaceOver) { // the program never releases the pointer it had before
    on_guest([] {
        const addr draw = create(), s = surface(draw, 640, 400);
        const Block iid(16), out(4);
        ASSERT_EQ(method(s, 0, {iid, out}), 0u);
        EXPECT_EQ(lock(out.as())[0], 0);
        EXPECT_EQ(method(out.as(), Release), 0u);
        method(draw, Release);
    });
}
TEST_F(DirectDraw, UnknownMethodsFailWithoutHarm) {
    on_guest([] {
        const addr draw = create(), s = surface(draw, 8, 8);
        EXPECT_EQ(method(s, 0x0c, {0}), 0x80004001u);                 // AddAttachedSurface
        EXPECT_EQ(method(s, 0x18, {0, 0, 0}), 0x80004001u);           // BltBatch
        fill(s, 7);
        EXPECT_EQ(lock(s)[63], 7);
        method(s, Release); method(draw, Release);
    });
}

// ---- the blitter behind it, against a straightforward model -----------------------------------------------------------
TEST(Pixels, RandomBlitsMatchTheModel) {
    using namespace ijh::win32;
    std::mt19937 random(11);
    const auto in = [&](int lo, int hi) { return lo + int(random() % uint32_t(hi - lo + 1)); };
    for (int round = 0; round < 3000; ++round) {
        const int sw = in(1, 20), sh = in(1, 20), dw = in(1, 24), dh = in(1, 24), pad = in(0, 3);
        std::vector<uint16_t> s(size_t(sw * sh)), d(size_t((dw + pad) * dh));
        for (auto& v : s) v = uint16_t(random() % 6);
        for (auto& v : d) v = uint16_t(random() % 6);
        const ijh::win32::Pixels from{reinterpret_cast<uint8_t*>(s.data()), sw, sh, 16, sw * 2, false, nullptr}, to{reinterpret_cast<uint8_t*>(d.data()), dw, dh, 16, (dw + pad) * 2, false, nullptr};
        WinRect a{in(-5, 20), in(-5, 20), 0, 0}, b{in(-5, 24), in(-5, 24), 0, 0};
        a.right = a.left + in(1, 20); a.bottom = a.top + in(1, 20);
        const bool same = round % 2;
        b.right = b.left + (same ? a.right - a.left : in(1, 30)); b.bottom = b.top + (same ? a.bottom - a.top : in(1, 30));
        BlitOptions o;
        if (round % 3 == 0) o.source_key = ColorKey{1, uint32_t(in(1, 3))};
        if (round % 5 == 0) o.dest_key = ColorKey{2, 4};
        o.mirror_x = round % 7 == 0; o.mirror_y = round % 11 == 0;
        auto want = d;
        const int w = b.right - b.left, h = b.bottom - b.top;
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const int tx = b.left + x, ty = b.top + y;
            const int fx = a.left + (2 * (o.mirror_x ? w - 1 - x : x) + 1) * (a.right - a.left) / (2 * w), fy = a.top + (2 * (o.mirror_y ? h - 1 - y : y) + 1) * (a.bottom - a.top) / (2 * h);
            if (tx < 0 || ty < 0 || tx >= dw || ty >= dh || fx < 0 || fy < 0 || fx >= sw || fy >= sh) continue;
            const uint16_t v = s[size_t(fy * sw + fx)];
            uint16_t& t = want[size_t(ty * (dw + pad) + tx)];
            if (o.source_key && v >= o.source_key->low && v <= o.source_key->high) continue;
            if (o.dest_key && (t < 2 || t > 4)) continue;
            t = v;
        }
        blit(to, b, from, a, o);
        ASSERT_EQ(d, want) << "round " << round;
    }
}
TEST(Pixels, ScrollingInsideOneSurface) {
    using namespace ijh::win32;
    for (const auto& [dx, dy] : {std::pair{0, 3}, {0, -3}, {2, 0}, {-2, 0}, {3, 2}, {-1, -4}}) {
        std::vector<uint16_t> v(20 * 20);
        for (size_t i = 0; i < v.size(); ++i) v[i] = uint16_t(i);
        const auto before = v;
        const ijh::win32::Pixels p{reinterpret_cast<uint8_t*>(v.data()), 20, 20, 16, 40, false, nullptr};
        blit(p, {5 + dx, 5 + dy, 15 + dx, 15 + dy}, p, {5, 5, 15, 15});
        for (int y = 5; y < 15; ++y) for (int x = 5; x < 15; ++x) ASSERT_EQ(v[size_t((y + dy) * 20 + x + dx)], before[size_t(y * 20 + x)]) << dx << "," << dy;
    }
}
