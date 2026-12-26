// What is drawn straight into a buffer: pictures, texts, lines and boxes for menus, dialogs, the display and films. The map and the objects go another way (spans.h).
#include "port/blit.h"
#include "port/screens.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace ijh::port::screen {
using namespace guest;
namespace {
constexpr uint16_t kNotDrawn = 0x1f;      // pure blue, in keyed pictures

uint16_t* row(int y) { return ptr<uint16_t>(canvas().pixels + addr(y) * canvas().pitch); }
void set_pixel(int16_t x, int16_t y, uint16_t colour) { if (x >= 0 && x < canvas().w && y >= 0 && y < canvas().h) row(y)[x] = colour; }

struct Area { int left, top, right, bottom; };                    // without right and bottom
// Runs of 16-bit pixels: 0 skip, 1 pixels, 2 one colour that is added. No picture has the other three kinds.
void draw_runs(int x0, int y0, const Surface& s, bool is_cut) {
    enum { Skip, Pixels, Added };
    const Canvas& c = canvas();
    const uint16_t* from = ptr<const uint16_t>(s.pixels);
    for (int y = y0; y < y0 + int(s.h) && y <= c.bottom; ++y) {
        for (int x = x0, end = x0 + int(s.w); x < end;) {
            const int kind = *from++, n = *from++;
            const auto each = [&](auto f) { if (y >= c.top) for (int k = std::max(0, c.left - x); k < n && x + k <= c.right; ++k) f(row(y)[x + k], k); };
            if (kind == Pixels) { each([&](uint16_t& p, int k) { p = from[k]; }); from += n; }
            if (kind == Added) {
                constexpr uint16_t kWithoutCarry = 0xfbdf;    // the lowest bits of red and green, as if both had 5 bits and lay one lower
                const uint16_t colour = *from++ & kWithoutCarry;
                // As in the original, the sum is only written if the edge of the screen cuts the picture. Otherwise nothing is seen of it.
                if (is_cut) each([&](uint16_t& p, int) {
                    uint32_t v = (p & kWithoutCarry) + colour;
                    if (v & 0x8000) v |= 0x7800;
                    if (v & 0x400) v |= 0x3c0;
                    if (v & 0x20) v |= 0x1f;
                    p = uint16_t(v);
                });
            }
            x += n;
        }
        ++from;                           // mark of the row's end
    }
}
// Runs of bytes, colours of a palette: pictures of films. The original draws them into a screen of 256 colours if they are cut, which never happens.
void draw_coloured_runs(int x0, const Area& to, int y0, const Surface& s, const uint16_t* palette) {
    enum { Long = 1, Pixels = 2 };
    const uint8_t* from = ptr<const uint8_t>(s.pixels);
    for (int y = y0; y < to.bottom; ++y) for (int x = x0, end = x0 + int(s.w); x < end;) {
        const int kind = *from++, n = kind & Long ? from[0] | from[1] << 8 : from[0];
        from += kind & Long ? 2 : 1;
        if (kind & Pixels) {
            if (y >= to.top) for (int k = std::max(0, to.left - x); k < n && x + k < to.right; ++k) row(y)[x + k] = palette[from[k]];
            from += n;
        }
        x += n;
    }
}

const Font::Glyph* glyph(char c, const Font& f) { return uint8_t(c) < std::size(f.glyphs) ? &f.glyphs[uint8_t(c)] : nullptr; }

void draw_box(int16_t x0, int16_t y0, int16_t w, int16_t h, uint16_t colour) {
    const Locked locked;
    const Canvas& c = canvas();
    const int left = std::max<int>(x0, 0), right = std::min<int>(x0 + w, c.w);
    for (int y = std::max<int>(y0, 0); y < std::min<int>(y0 + h, c.h); ++y) if (left < right) std::fill(row(y) + left, row(y) + right, colour);
}
void draw_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t colour) {
    const Locked locked;
    const int w = 2 * std::abs(x1 - x0), h = 2 * std::abs(y1 - y0), step_x = x1 < x0 ? -1 : 1, step_y = y1 < y0 ? -1 : 1;
    int x = x0, y = y0;
    const auto go = [&](int& along, int end, int step, int length, int& across, int side, int rest) {
        for (int off = rest - length / 2;; along += step, off += rest) {
            set_pixel(int16_t(x), int16_t(y), colour);
            if (along == end) return;
            if (off >= 0) { off -= length; across += side; }
        }
    };
    if (w > h) go(x, x1, step_x, w, y, step_y, h);
    else go(y, y1, step_y, h, x, step_x, w);
}

void make_picture(Surface& s, int w, int h) {
    s = {.type = Surface::Plain, .w = uint32_t(w), .h = uint32_t(h), .origin_x = 0, .origin_y = 0, .flags = 1, .unused = {}, .bytes = uint32_t(w * h * 2), .pixels = 0, .palette = 0};
    s.pixels = resource::allocate(s.bytes);
}
struct Pixels { uint16_t* at; int row; };
struct Rectangle { int x, y, w, h; };
// Every pixel of the larger or smaller picture is one of the original's.
void scale(Pixels from, const Rectangle& what, Pixels to, const Rectangle& where) {
    // The last row holds the source of each column until it is painted itself. That can only be seen if the height is 0.
    uint16_t* const columns = to.at + (where.y + where.h - 1) * to.row + where.x;
    int column = 0, done = 0, n = 0;
    do {
        columns[n] = uint16_t(column);
        for (done += what.w; done >= where.w && where.w; done -= where.w) ++column;
    } while (++n < where.w);
    const uint16_t* source = from.at + what.y * from.row + what.x;
    uint16_t* target = to.at + where.y * to.row + where.x;
    done = n = 0;
    do {
        for (int x = 0; x < where.w; ++x) target[x] = source[columns[x]];
        target += to.row;
        for (done += what.h; done >= where.h && where.h; done -= where.h) source += from.row;
    } while (++n < where.h);
}

// ---- fonts ---------------------------------------------------------------------------------------------------------------------------------------------
constexpr uint32_t kHeader = offsetof(Font, pixels);
Font* new_font() { return ptr<Font>(resource::allocate(sizeof(Font))); }
addr& pixels_of(Font& f) { return ref<addr>(to_guest(&f) + kHeader); }

// ---- for the comparison ----------------------------------------------------------------------------------------------------------------------------------
using Outputs = resource::Outputs;
void target_pixels(const Call&, Outputs& out) {
    if (!target()) return;
    const Buffer* b = &ref<Buffer>(target());
    while (b->link->is_part) b = &ref<Buffer>(b->link->whole);
    const platform::Pixels p = platform::lock(b->link->picture);
    out.push_back({p.at, uint32_t(p.pitch * p.h)});
}
template <class T> T some(std::mt19937& r, T from, T to) { return T(from + T(r() % uint32_t(to - from + 1))); }
struct Invented { Surface surface; char text[64]; uint16_t palette[256]; uint16_t pixels[0x8000]; };
Invented& invented(int n = 0) { static const addr a = alloc(2 * sizeof(Invented)); return ref<Invented[2]>(a)[n]; }
Surface& vary_surface(std::mt19937& r, uint32_t type, int place = 0) {
    Invented& v = invented(place);
    for (uint16_t& c : v.palette) c = uint16_t(r());
    Surface& s = v.surface;
    s = {.type = type, .w = some(r, 1u, 200u), .h = some(r, 1u, 40u), .origin_x = some(r, -20, 40), .origin_y = some(r, -20, 40), .flags = 1, .unused = {}, .bytes = 0, .pixels = to_guest(v.pixels), .palette = to_guest(v.palette)};
    if (type < 3) for (uint32_t k = 0; k < s.w * s.h; ++k) v.pixels[k] = r() % 4 ? uint16_t(r()) : kNotDrawn;
    if (type == 3) {
        uint16_t* p = v.pixels;
        for (uint32_t y = 0; y < s.h; ++y) {
            for (uint32_t x = 0; x < s.w;) {
                const uint16_t n = uint16_t(some(r, 1u, std::min(s.w - x, 60u))), kind = uint16_t(r() % 3);
                *p++ = kind; *p++ = n; x += n;
                if (kind) for (int k = kind == 1 ? n : 1; k > 0; --k) *p++ = uint16_t(r());
            }
            *p++ = 0x29a;
        }
    }
    if (type == 4) {
        uint8_t* p = reinterpret_cast<uint8_t*>(v.pixels);
        for (uint32_t y = 0; y < s.h; ++y) for (uint32_t x = 0; x < s.w;) {
            const uint32_t n = some(r, 1u, s.w - x), kind = r() % 4;
            *p++ = uint8_t(kind); *p++ = uint8_t(n); x += n;
            if (kind & 1) *p++ = uint8_t(n >> 8);
            if (kind & 2) for (uint32_t k = 0; k < n; ++k) *p++ = uint8_t(r());
        }
    }
    return s;
}
void vary_limits(std::mt19937& r) {       // no script sets any
    Buffer& b = ref<Buffer>(target());
    if (r() % 3 == 0) { b.left = some(r, 0, 100); b.top = some(r, 0, 100); }
}
void vary_picture(std::mt19937& r, Regs& regs) {
    vary_limits(r);
    regs.ebx = to_guest(&vary_surface(r, some(r, 1u, 3u)));
    regs.eax = uint32_t(some(r, -230, canvas().w + 60)); regs.edx = uint32_t(some(r, -80, canvas().h + 60));
}
void vary_film(std::mt19937& r, Regs& regs) {
    const Surface& s = vary_surface(r, some(r, 1u, 4u), 1);        // another place, because the original draws a picture by way of this function
    const bool whole = s.type == 4;       // the original cannot cut this kind
    regs.esi = to_guest(&s); regs.edx = s.palette; regs.ecx = 0;
    regs.eax = uint32_t(whole ? some(r, 0, canvas().w - int(s.w)) + s.origin_x : some(r, -230, canvas().w + 60));
    regs.ebx = uint32_t(whole ? some(r, 0, canvas().h - int(s.h) - 1) + s.origin_y : some(r, -80, canvas().h + 60));
}
void vary_text(std::mt19937& r, Regs& regs) {
    Invented& v = invented();
    const int n = some(r, 0, 12);         // short, because the original calls a function for each pixel that others compare as well
    for (int k = 0; k < n; ++k) v.text[k] = char(some(r, 1, 127));
    v.text[n] = 0;
    const addr f = ref<addr>(kFontList + r() % kFonts * 4);
    regs.eax = uint32_t(some(r, -80, canvas().w + 20)); regs.edx = uint32_t(some(r, -30, canvas().h + 20)); regs.ebx = to_guest(v.text); regs.ecx = f;
}
void vary_width(std::mt19937& r, Regs& regs) { vary_text(r, regs); regs.eax = regs.ebx; regs.edx = regs.ecx; }
void vary_line(std::mt19937& r, Call& c) {
    const bool near = r() % 2;
    c.r.eax = uint32_t(some(r, -100, 740)); c.r.edx = uint32_t(some(r, -100, 500));
    c.r.ebx = near ? c.r.eax + uint32_t(some(r, -9, 9)) : uint32_t(some(r, -100, 740)); c.r.ecx = near ? c.r.edx + uint32_t(some(r, -9, 9)) : uint32_t(some(r, -100, 500));
    c.args[0] = r();
}
void vary_box(std::mt19937& r, Call& c) {
    const auto near = [&](int edge) { return uint32_t(r() % 2 ? edge + some(r, -30, 10) : some(r, -30, 10)); };
    c.r.eax = near(canvas().w); c.r.edx = near(canvas().h); c.r.ebx = uint32_t(some(r, -5, 40)); c.r.ecx = uint32_t(some(r, -5, 20));
    c.args[0] = r();
}
void vary_scale(std::mt19937& r, Call& c) { // out of one screen's worth of pixels into the other
    const platform::Pixels from = platform::lock(shown_buffer().link->picture), to = platform::lock(next_buffer().link->picture);
    const uint32_t w = some(r, 0u, 640u), h = some(r, 1u, 400u), sw = some(r, 0u, 640u), sh = some(r, 0u, 400u);
    c.r.eax = from.at; c.r.edx = uint32_t(from.pitch / 2); c.r.ebx = some(r, 0u, 640 - sw); c.r.ecx = some(r, 0u, 400 - sh);
    const uint32_t a[] = {sw, sh, to.at, uint32_t(to.pitch / 2), some(r, 0u, 640 - w), some(r, 0u, 400 - h), w, h};
    std::ranges::copy(a, c.args);
}
void screen_pixels(const Call&, Outputs& out) {
    const platform::Pixels to = platform::lock(next_buffer().link->picture);
    out.push_back({to.at, uint32_t(to.pitch * to.h)});
}
void vary_cut(std::mt19937& r, Call& c) {
    Invented& v = invented();
    const uint32_t w = some(r, 1u, 90u), h = some(r, 1u, 90u);
    for (int k = 0; k < 0x8000; k += 7) v.pixels[k] = uint16_t(r());
    c.r.eax = to_guest(v.pixels); c.r.edx = some(r, w, 180u); c.r.ebx = some(r, 0u, c.r.edx - w); c.r.ecx = some(r, 0u, 180 - h);
    c.args[0] = w; c.args[1] = h; c.args[2] = to_guest(&v.surface);
}
void vary_thumbnail(std::mt19937& r, Call& c) {
    vary_cut(r, c);
    const uint32_t a[] = {c.args[0], c.args[1], some(r, 1u, 120u), some(r, 1u, 120u), c.args[2]};
    std::ranges::copy(a, c.args);
}
template <int N> void given_surface(const Call& c, Outputs& out) { out.push_back({c.args[N], sizeof(Surface)}); }
void vary_release(std::mt19937& r, Regs& regs) {
    Surface& s = vary_surface(r, 1);
    s.flags = r() % 4; s.pixels = s.flags & 1 ? resource::allocate(r() % 999 + 1) : 0;
    regs.eax = to_guest(&s);
}
void surface_at_eax(const Call& c, Outputs& out) { out.push_back({c.r.eax, sizeof(Surface)}); }
void name_at_eax(const Call& c, Outputs& out) { out.push_back(resource::whole(c.r.eax)); }

void on_draw(Call& c) { const Surface& s = ref<Surface>(c.r.ebx); draw_surface(int(c.r.eax), int(c.r.edx), s, ptr<const uint16_t>(s.palette)); }
void on_draw_film(Call& c) { draw_surface(int(c.r.eax), int(c.r.ebx), ref<Surface>(c.r.esi), ptr<const uint16_t>(c.r.edx)); }
void on_scale(Call& c) {
    const uint32_t* const a = c.args;
    const auto half = [&](int n) { return int(uint16_t(a[n])); };
    scale({ptr<uint16_t>(c.r.eax), int(uint16_t(c.r.edx))}, {int(uint16_t(c.r.ebx)), int(uint16_t(c.r.ecx)), half(0), half(1)}, {ptr<uint16_t>(a[2]), half(3)}, {half(4), half(5), half(6), half(7)});
}
void on_thumbnail(Call& c) { // [0x4301b8]
    Surface& s = ref<Surface>(c.args[4]);
    const int w = uint16_t(c.args[2]), h = uint16_t(c.args[3]);
    make_picture(s, w, h);
    scale({ptr<uint16_t>(c.r.eax), int(uint16_t(c.r.edx))}, {int(uint16_t(c.r.ebx)), int(uint16_t(c.r.ecx)), int(uint16_t(c.args[0])), int(uint16_t(c.args[1]))}, {ptr<uint16_t>(s.pixels), w}, {0, 0, w, h});
}

// Goes with them: 0x42ff18 0x402c44 0x42f730
// Never needed: 0x402d1f and 0x402e42 draw into a screen of 256 colours. 0x426530 and 0x42f318 write the picture into a file for an operation that no script
// uses, and would read the pixels of a buffer that is not locked, from address 0. Nothing calls 0x42f704 and 0x42fc04.
constexpr Function kFunctions[] = {
    {.where = 0x40120c, .name = "draw a picture of a film", .run = on_draw_film, .prologue = 6, .result = 0, .outputs = target_pixels, .vary = vary_film, .variations = 1500},
    {.where = 0x42fe80, .name = "draw a picture", .run = on_draw, .prologue = 6, .result = 0, .outputs = target_pixels, .vary = vary_picture, .variations = 1500},
    {.where = 0x42fc0c, .name = "draw a text", .run = [](Call& c) { draw_text(int16_t(c.r.eax), int16_t(c.r.edx), ptr<const char>(c.r.ebx), ref<Font>(c.r.ecx)); }, .prologue = 6, .result = 0, .outputs = target_pixels, .vary = vary_text, .variations = 500},
    {.where = 0x42fbd4, .name = "width of a text", .run = [](Call& c) { c.r.eax = uint32_t(text_width(ptr<const char>(c.r.eax), ref<Font>(c.r.edx))); }, .prologue = 6, .vary = vary_width},
    {.where = 0x42fd48, .name = "draw a line", .run = [](Call& c) { draw_line(int16_t(c.r.eax), int16_t(c.r.edx), int16_t(c.r.ebx), int16_t(c.r.ecx), uint16_t(c.args[0])); },
     .prologue = 6, .stack_arguments = 1, .callee_pops = true, .result = 0, .outputs = target_pixels, .vary_call = vary_line, .variations = 500,
     .probe = [](Call&, addr) {}},
    {.where = 0x42fea0, .name = "draw a box", .run = [](Call& c) { draw_box(int16_t(c.r.eax), int16_t(c.r.edx), int16_t(c.r.ebx), int16_t(c.r.ecx), uint16_t(c.args[0])); },
     .prologue = 5, .stack_arguments = 1, .callee_pops = true, .result = 0, .outputs = target_pixels, .vary_call = vary_box, .variations = 500, .probe = [](Call&, addr) {}},
    {.where = 0x430054, .name = "draw a buffer scaled", .run = on_scale, .prologue = 6, .stack_arguments = 8, .callee_pops = true, .result = 0, .outputs = screen_pixels, .vary_call = vary_scale, .variations = 500, .probe = [](Call&, addr) {}},
    {.where = 0x4301b8, .name = "make a scaled picture", .run = on_thumbnail, .prologue = 6, .stack_arguments = 5, .callee_pops = true, .result = 0, .outputs = given_surface<4>, .vary_call = vary_thumbnail, .variations = 2000,
     .probe = [](Call& c, addr m) { c.args[4] = m; }},
    {.where = 0x42ffb0, .name = "cut out a picture",
     .run = [](Call& c) { cut_picture(ptr<uint16_t>(c.r.eax), uint16_t(c.r.edx), uint16_t(c.r.ebx), uint16_t(c.r.ecx), uint16_t(c.args[0]), uint16_t(c.args[1]), ref<Surface>(c.args[2])); },
     .prologue = 5, .stack_arguments = 3, .callee_pops = true, .result = 0, .outputs = given_surface<2>, .vary_call = vary_cut, .variations = 2000, .probe = [](Call& c, addr m) { c.args[2] = m; }},
    {.where = 0x42f718, .name = "drop a picture", .run = [](Call& c) { resource::release_pixels(ref<Surface>(c.r.eax)); }, .prologue = 6, .result = 0, .outputs = surface_at_eax, .vary = vary_release, .variations = 1000},
    {.where = 0x42f790, .name = "load a font", .run = [](Call& c) { c.r.eax = to_guest(load_font(c.r.eax)); }, .prologue = 5, .outputs = name_at_eax},
    {.where = 0x42f938, .name = "load a plain font", .run = [](Call& c) { c.r.eax = to_guest(load_plain_font(c.r.eax)); }, .prologue = 5, .outputs = name_at_eax},
    {.where = 0x42fbb8, .name = "free a font", .run = [](Call& c) { free_font(c.r.eax); }, .prologue = 6, .result = 0, .outputs = [](const Call& c, Outputs& out) { out.push_back({c.r.eax, sizeof(Font)}); }},
    {.where = 0x430270, .name = "start the lists of pieces", .run = [](Call& c) { start_drawing(int(c.r.eax), int(c.r.edx), c.r.ebx, c.r.ecx); }, .prologue = 5, .result = 0, .prove = not_compared, .shown_by = 0x4315e4},
    {.where = 0x430328, .name = "end the lists of pieces", .run = [](Call&) { end_drawing(); }, .prologue = 10, .result = 0, .prove = not_compared, .shown_by = 0x4315e4},
};
} // namespace

void draw_surface(int x, int y, const Surface& s, const uint16_t* palette) {
    if (!s.pixels) { resource::give_up("A picture without pixels cannot be drawn."); return; }
    const Locked locked;
    const Canvas& c = canvas();
    const int left = x - s.origin_x, top = y - s.origin_y, right = left + int(s.w), bottom = top + int(s.h);
    // As in the original, a picture of which only the first row would be seen, at the bottom, is left out.
    if (left > c.right || right <= c.left || top >= c.bottom || bottom <= c.top) return;
    const Area to{std::max(left, c.left), std::max(top, c.top), std::min(right, c.w), std::min(bottom, c.h)};
    const auto from = [&](int at) { return ptr<const uint16_t>(s.pixels) + size_t(at - top) * s.w + (to.left - left); };
    switch (s.type) {
    case Surface::Plain:
        for (int k = to.top; k < to.bottom; ++k) std::memcpy(row(k) + to.left, from(k), size_t(to.right - to.left) * 2);
        break;
    case Surface::Keyed:
        for (int k = to.top; k < to.bottom; ++k) {
            const uint16_t* p = from(k);
            uint16_t* const r = row(k);
            for (int n = to.left; n < to.right; ++n, ++p) if (*p != kNotDrawn) r[n] = *p;
        }
        break;
    // As in the original, such a picture is shown too far to the left by as much as the left edge of the screen cuts off.
    case 3: draw_runs(2 * left - to.left, top, s, to.left != left || to.top != top || to.right != right || to.bottom != bottom); break;
    case 4: draw_coloured_runs(left, to, top, s, palette); break;
    default: resource::give_up("A picture of this kind cannot be drawn.");
    }
}
void draw_text(int16_t x, int16_t y, const char* text, const Font& f) {
    const Locked locked;
    for (; *text; ++text) {
        const Font::Glyph* const g = glyph(*text, f);
        if (!g) continue;
        for (int r = 0; r < f.height; ++r) for (int k = 0; k < g->width; ++k)
            if (const uint16_t c = f.pixels.get()[r * f.columns + g->column + k]) set_pixel(int16_t(x + k), int16_t(y + r), c);
        x = int16_t(x + g->width);
    }
}
int text_width(const char* text, const Font& f) {
    int width = 0;
    for (; *text; ++text) if (const Font::Glyph* const g = glyph(*text, f)) width += g->width;
    return width;
}
bool has_pixels(const Surface& s) { return s.flags & 1 && s.pixels; }
void cut_picture(const uint16_t* from, int from_row, int x, int y, int w, int h, Surface& to) {
    make_picture(to, w, h);
    for (int k = 0; k < h; ++k) std::memcpy(ptr<uint16_t>(to.pixels) + k * w, from + (y + k) * from_row + x, size_t(w) * 2);
}
void start_drawing(int w, int h, uint32_t, uint32_t) {        // the original wants to know how many pieces there may be
    ref<int32_t>(0x512ed8) = w; ref<int32_t>(0x512ee0) = h;
    guest::call(0x431744);                // empties the picture
}
void end_drawing() {}

Font* load_font(addr name) {
    static const char mode[] = "rb";
    Font* f = new_font();
    if (!f) return nullptr;
    addr itself = to_guest(f);
    resource::File* const in = resource::open_file(ptr<char>(name), mode);
    if (!in) { resource::release(itself); return nullptr; }
    bool good = resource::read(*in, f, kHeader, 1) == 1;
    if (good) {
        const uint32_t pixels = uint32_t(f->columns) * f->height;
        pixels_of(*f) = resource::allocate(pixels * 2);
        good = resource::read(*in, f->pixels.get(), pixels * 2, 1) == 1;
        if (good) {
            const PixelFormat to = screen_format();
            for (uint16_t& c : std::span(f->pixels.get(), pixels)) c = uint16_t((c >> 10 & 31) << to.red | (c >> 5 & 31) << to.green | (c & 31) << to.blue);
        } else resource::release(pixels_of(*f));
    }
    resource::close_file(in);
    if (!good) { resource::release(itself); return nullptr; }
    return f;
}
Font* load_plain_font(addr name) {
    static const char mode[] = "rb";
    constexpr uint32_t kSide = 8, kCharacters = 128, kColumns = kSide * kCharacters;
    Font* f = new_font();
    if (!f) return nullptr;
    addr itself = to_guest(f);
    pixels_of(*f) = resource::allocate(kColumns * kSide * 2);
    addr bits = resource::allocate(kColumns);
    resource::File* const in = resource::open_file(ptr<char>(name), mode);
    const bool good = in && resource::read(*in, ptr(bits), kColumns, 1) == 1;
    if (in) resource::close_file(in);
    if (!good) {
        resource::release(bits); resource::release(pixels_of(*f)); resource::release(itself);
        return nullptr;
    }
    const PixelFormat to = screen_format();
    const uint16_t white = uint16_t(31 << to.red | 31 << to.green | 31 << to.blue);
    f->height = kSide; f->columns = kColumns;
    for (uint32_t c = 0; c < kCharacters; ++c) {
        f->glyphs[c] = {uint8_t(kSide), uint16_t(c * kSide)};
        for (uint32_t y = 0; y < kSide; ++y) for (uint32_t x = 0; x < kSide; ++x)      // the lowest bit is on the left
            f->pixels.get()[y * kColumns + c * kSide + x] = ref<uint8_t>(bits + c * kSide + y) >> x & 1 ? white : 0;
    }
    resource::release(bits);
    return f;
}
void free_font(addr f) {
    resource::release(pixels_of(ref<Font>(f)));
    resource::release(f);
}
std::span<const Function> drawing_functions() { return kFunctions; }
} // namespace ijh::port::screen
