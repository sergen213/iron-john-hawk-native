// The picture of a level, from the calls that put images into it to the finished pixels.
#include "core/log.h"
#include "port/blit.h"
#include "port/data.h"
#include "port/drawing.h"
#include "port/listener.h"
#include "port/objects_draw.h"
#include "port/port.h"
#include "port/spans.h"
#include <cstring>
#include <format>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace ijh::port {
namespace {
Listener g_nobody;
Listener* g_listener = &g_nobody;
} // namespace
void set_listener(Listener* l) { g_listener = l ? l : &g_nobody; }
Listener& listener() { return *g_listener; }

namespace {
Spans g_spans;                            // of the picture being drawn; guest thread only

#pragma pack(push, 1)
struct OriginalPiece { uint8_t kind, flags; addr data; int16_t skip, count; uint32_t palette; uint16_t cut; }; // as its callers hand it over
#pragma pack(pop)
Piece piece_at(addr a) {
    const auto& o = ref<OriginalPiece>(a);
    Piece p;
    p.kind = Piece::Kind(o.kind & 3); p.flags = o.flags;
    p.data = ptr<const uint8_t>(o.data);
    p.skip = o.skip; p.count = o.count; p.cut = o.cut;
    if (p.kind == Piece::Coloured) p.palette = ptr<const uint16_t>(o.palette); else p.colour = uint16_t(o.palette);
    return p;
}
struct Screen { uint8_t* pixels; int pitch; };
Screen screen() { return {ptr<uint8_t>(ref<addr>(0x44704c)), ref<int32_t>(0x447048)}; }  // while it is locked

void reset() { g_spans.reset(ref<int32_t>(0x512ed8), ref<int32_t>(0x512ee0)); }

struct Placed { int x, y; Piece piece; };
std::vector<Placed>* g_rehearsed = nullptr;   // instead of the picture, while ours only shows what it would do
std::vector<Placed>* g_watched = nullptr;     // what the original puts into the picture meanwhile
bool g_only_watched = false;                  // and nothing really gets there
void place(int x, int y, const Piece& p) {
    if (rehearsing()) { if (g_rehearsed) g_rehearsed->push_back({int16_t(x), int16_t(y), p}); }
    else g_spans.insert(int16_t(x), int16_t(y), p);
}
void insert(const uint32_t* args) { place(int16_t(args[0]), int16_t(args[1]), piece_at(args[2])); }

const Effects* effects_at(addr a) { return a ? ptr<const Effects>(a) : nullptr; }
// Only for drawing that really takes place, by ours or, in a comparison, by the original.
template <class F> void tell(F f) { if (!rehearsing() && !g_only_watched) f(listener()); }
void tell_image(int x, int y, const resource::Surface& s, const Effects* e) { tell([&](Listener& l) { l.image(int16_t(x), int16_t(y), s, e); }); }
void tell_image(const guest::Call& c) { tell_image(int(c.r.eax), int(c.r.edx), ref<resource::Surface>(c.r.ebx), effects_at(c.r.ecx)); }
void draw_image(int x, int y, const resource::Surface& s, const Effects* e) {
    tell_image(x, y, s, e);
    cut_image(int16_t(x), int16_t(y), s, e, place);
}
void draw_image(guest::Call& c) { draw_image(int16_t(c.r.eax), int16_t(c.r.edx), ref<resource::Surface>(c.r.ebx), effects_at(c.r.ecx)); }
void draw_plain(guest::Call& c) { draw_image(int(c.r.eax), int(c.r.edx), ref<resource::Surface>(c.r.ebx), nullptr); }
void draw_map(int x, int y, const Map& map) {
    tell([&](Listener& l) { l.map_begins(x, y, map); });
    const int w = map.tile_w, h = map.tile_h;
    const int last_column = (x + view().width + w - 1) / w, last_row = (y + view().height + h - 1) / h;
    for (int column = x / w; uint16_t(column) < uint16_t(last_column); ++column)
        for (int row = y / h; uint16_t(row) < uint16_t(last_row); ++row) {
            const int16_t cell = ref<int16_t>(map.cells + addr(row * map.columns + column) * 4);
            const int at_x = column * w - camera_x(), at_y = row * h - camera_y();
            if (cell > 0) { const Tile tile(cell); draw_image(at_x, at_y, *tile.operator->(), nullptr); }
            else if (!rehearsing()) {     // black, directly on the screen
                guest::Regs r{};
                r.eax = uint32_t(int32_t(int16_t(at_x))); r.edx = uint32_t(int32_t(int16_t(at_y))); r.ebx = uint32_t(w); r.ecx = uint32_t(h);
                guest::call_with(0x42fea0, r, {0});
            }
        }
    tell([](Listener& l) { l.map_ends(); });
}
void draw_map(guest::Call& c) { draw_map(int32_t(c.r.eax), int32_t(c.r.edx), ref<Map>(c.r.ebx)); c.r.eax = 1; }
void draw_mask(const Mask& m, int x0, int y0, int x1, int y1) {
    tell([&](Listener& l) { l.map_in_front(m, x0, y0, x1, y1); });
    cut_map(m, x0, y0, x1, y1, place);
}
void draw_mask(guest::Call& c) { draw_mask(ref<Mask>(c.args[0]), int32_t(c.args[1]), int32_t(c.args[2]), int32_t(c.args[3]), int32_t(c.args[4])); }
void paint() {
    guest::call(0x42eddc);                // locks the picture
    g_spans.paint(screen().pixels, screen().pitch);
    guest::call(0x42ee94);
}

bool same(const Placed& a, const Placed& b) {
    const Piece &p = a.piece, &q = b.piece;
    if (a.x != b.x || a.y != b.y || p.kind != q.kind || p.flags != q.flags || p.skip != q.skip || p.count != q.count) return false;
    if (p.kind == Piece::Filled) return p.colour == q.colour;
    return p.data == q.data && (p.kind != Piece::Coloured || (p.palette == q.palette && p.cut == q.cut));
}
addr at(const void* p) { return addr(reinterpret_cast<uintptr_t>(p)); }
constexpr Painter kPainter = {
    .image = [](int x, int y, const resource::Surface& s, const Effects& e) { draw_image(x, y, s, &e); },
    .map = [](Mask& m, int x0, int y0, int x1, int y1) { draw_mask(m, x0, y0, x1, y1); },
};
void draw_all_objects(guest::Call&) { draw_objects(kPainter); }
void draw_in_front(guest::Call& c) {
    draw_map_in_front(kPainter, int32_t(c.r.edx), int32_t(c.r.ebx), int32_t(c.r.ecx), int32_t(c.args[0]), int32_t(c.args[1]), int32_t(c.args[2]), int32_t(c.args[3]));
}

// Images and piles of pieces that play rarely or never shows.
struct Random {
    std::mt19937 bits{1998};
    int operator()(int from, int to) { return std::uniform_int_distribution(from, to)(bits); }
    bool once_in(int n) { return (*this)(1, n) == 1; }
};
struct Invented {
    static constexpr uint32_t kBytes = 0x20000;
    resource::Surface surface;
    Effects effects;
    uint16_t palettes[2][257];            // one more, because "add" reads two at once
    uint8_t data[kBytes];
};
Invented& invented() {
    static const addr where = resource::allocate(sizeof(Invented));
    return ref<Invented>(where);
}
void invent_image(Random& random, Invented& v) {
    for (auto& palette : v.palettes) for (uint16_t& c : palette) c = uint16_t(random(0, 0xffff));
    auto& s = v.surface;
    s = {};
    s.type = uint32_t(random(1, 6)); s.w = uint32_t(random(1, s.type < 3 ? 200 : 700)); s.h = uint32_t(random(1, 60));
    s.origin_x = random(-50, 200); s.origin_y = random(-50, 200);
    s.pixels = at(v.data); s.palette = at(v.palettes[0]);
    uint32_t n = 0;
    const auto byte = [&](int b) { v.data[n++] = uint8_t(b); };
    const auto put_word = [&](int w) { byte(w); byte(w >> 8); };
    if (s.type > 2) for (uint32_t row = 0; row < s.h; ++row) for (int left = int(s.w); left > 0;) {
        int run = random(1, std::min(left, random.once_in(4) ? 600 : 40));
        if (s.type == 3) {
            const int op = random(0, 3);
            if (op == 3) { put_word(0x29a); continue; }
            put_word(op); put_word(run);
            if (op == 1) for (int k = 0; k < run; ++k) put_word(random(0, 0xffff));
            if (op == 2) put_word(random(0, 0xffff));
        } else if (s.type == 5) {
            const int gap = random(0, std::min(left, 200));
            run = random(0, std::min(left - gap, 255));
            byte(gap); byte(run);
            run += gap;
        } else {
            const bool is_long = run > 255 || random.once_in(3), pixels = random(0, 1);
            byte(int(is_long) | int(pixels) << 1 | (s.type == 6 ? random(0, 63) << 2 : 0));
            if (is_long) put_word(run); else byte(run);
            if (pixels) for (int k = 0; k < run; ++k) byte(random(0, 255));
        }
        left -= run;
        if (n > Invented::kBytes - 4000) { s.h = row; break; }
    }
    s.bytes = s.type > 2 ? n : s.w * s.h * 2;
    auto& e = v.effects;
    e = {};
    e.flags = uint16_t(random.once_in(4) ? 2 : 0);
    if (random.once_in(3)) { e.mixed = 1; e.mix_flags = random(0, 1) ? 0x10 : 0; }
    e.mirrored = uint32_t(random(0, 1));
    e.scanned = random.once_in(3); e.scan_row = uint16_t(random(0, 60));
    e.dx = int16_t(random(-300, 300)); e.dy = int16_t(random(-300, 300));
    if (random(0, 1)) e.palette.value = at(v.palettes[1]);
}

// Whether ours would put the same pieces into the picture, in the same order.
// `undo` takes back what ours has changed elsewhere.
template <guest::Handler Run, int Arguments = 0> bool prove_pieces(guest::Call& c, addr original, void (*undo)() = nullptr) {
    const guest::Regs entry = c.r;
    std::vector<Placed> ours, theirs;
    {
        [[maybe_unused]] const Rehearsal only_ours;
        auto* const before = std::exchange(g_rehearsed, &ours);
        Run(c);
        g_rehearsed = before;
    }
    if (undo) undo();
    c.r = entry;
    auto* const before = std::exchange(g_watched, &theirs);
    if constexpr (Arguments == 5) c.r.eax = guest::call_with(original, c.r, {c.args[0], c.args[1], c.args[2], c.args[3], c.args[4]});
    else if constexpr (Arguments == 4) c.r.eax = guest::call_with(original, c.r, {c.args[0], c.args[1], c.args[2], c.args[3]});
    else c.r.eax = guest::call_with(original, c.r);
    g_watched = before;
    if (before) before->insert(before->end(), theirs.begin(), theirs.end());
    size_t k = 0;
    while (k < ours.size() && k < theirs.size() && same(ours[k], theirs[k])) ++k;
    if (k == ours.size() && k == theirs.size()) return true;
    if (static int told = 0; told++ < 10) {
        std::string s;
        for (const auto* list : {&ours, &theirs}) if (k < list->size()) {
            const auto& [x, y, p] = (*list)[k];
            s += std::format(" [{},{} kind {} flags {:#x} skip {} count {} cut {} data {} colour {:#x}]", x, y, int(p.kind), p.flags, p.skip, p.count, p.cut, static_cast<const void*>(p.data), p.colour);
        } else s += " [nothing]";
        log::error(log::Cat::Simulation, "{} pieces instead of {}, piece {} is{} (called from {:#x})", ours.size(), theirs.size(), k, s, entry.eip);
    }
    return false;
}

// Ours paints a copy of the screen, then the original the real one.
bool prove_paint(guest::Call& c, addr original) {
    const Screen s = screen();
    const size_t bytes = size_t(s.pitch) * size_t(g_spans.height());
    static std::vector<uint8_t> ours;
    ours.assign(s.pixels, s.pixels + bytes);
    g_spans.paint(ours.data(), s.pitch);
    c.r.eax = guest::call_with(original, c.r);
    // The last line is not painted. What a shadow at the end of the line before spills into it does not matter: it is made black.
    int wrong = 0, x = 0, y = 0;
    for (int row = 0; row + 1 < g_spans.height(); ++row) {
        const auto* a = reinterpret_cast<const uint16_t*>(&ours[size_t(row) * size_t(s.pitch)]);
        const auto* b = reinterpret_cast<const uint16_t*>(s.pixels + ptrdiff_t(row) * s.pitch);
        for (int k = 0; k < g_spans.width(); ++k) if (a[k] != b[k] && !wrong++) { x = k; y = row; }
    }
    if (static int told = 0; wrong && told++ < 10) {
        const auto pixel = [&](const uint8_t* p) { uint16_t v; std::memcpy(&v, p + ptrdiff_t(y) * s.pitch + x * 2, 2); return v; };
        log::error(log::Cat::Simulation, "the picture differs in {} pixels, first at {},{}: {:#06x} instead of {:#06x}", wrong, x, y, pixel(ours.data()), pixel(s.pixels));
    }
    return !wrong;
}

// Random pieces on top of each other in the empty picture, painted by both onto random pixels.
void try_piles() {
    if (static bool tried = false; !screen().pixels || std::exchange(tried, true)) return;
    Random random;
    Invented& v = invented();
    const Screen s = screen();
    const size_t bytes = size_t(s.pitch) * size_t(g_spans.height());
    const std::vector<uint8_t> before(s.pixels, s.pixels + bytes);
    const addr piece = resource::allocate(0x18);
    for (int n = 0; n < 60; ++n) {
        for (auto& palette : v.palettes) for (uint16_t& c : palette) c = uint16_t(random(0, 0xffff));
        for (int k = 0; k < 4096; ++k) v.data[k] = uint8_t(random(0, 255));
        for (size_t k = 0; k + 1 < bytes; k += 2) { const uint16_t c = uint16_t(random.bits()); std::memcpy(s.pixels + k, &c, 2); }
        for (int k = 0; k < 4000; ++k) {
            auto& p = ref<OriginalPiece>(piece);
            p = {};
            p.kind = uint8_t(random(1, 3));
            p.count = int16_t(random(1, random.once_in(4) ? 700 : 60));
            p.data = at(v.data) + addr(random(0, 1000));
            if (p.kind == Piece::Coloured) {
                p.palette = at(v.palettes[random(0, 1)]);
                p.flags = uint8_t(random(0, 2) ? (random(0, 1) ? Piece::Mirrored : 0) | (random.once_in(3) ? Piece::Scanned : 0) : Piece::Mixed | (random(0, 1) ? Piece::Adds : 0));
            } else if (p.kind == Piece::Filled) { p.palette = uint32_t(random(0, 0xffff)); if (random(0, 1)) p.flags = Piece::Mixed; }
            const int x = random(-100, g_spans.width() + 20), y = random(-2, 40);  // few lines, so that they get deep
            guest::call(0x4304a8, {uint32_t(x), uint32_t(y), piece});
        }
        guest::call(0x4315e4);            // both, by way of the hooks
        guest::call(0x431744);
    }
    std::ranges::copy(before, s.pixels);
}
bool prove_image(guest::Call& c, addr original) {
    tell_image(c);
    bool equal = true;
    if (static bool tried = false; !std::exchange(tried, true)) {
        Random random;
        Invented& v = invented();
        const guest::Regs entry = c.r;
        const bool only_watched = std::exchange(g_only_watched, true);
        auto* const outer = std::exchange(g_watched, nullptr);
        for (int n = 0; n < 20000; ++n) {
            invent_image(random, v);
            c.r.eax = uint32_t(random(-300, 900)); c.r.edx = uint32_t(random(-100, 600));
            c.r.ebx = at(&v.surface); c.r.ecx = random.once_in(5) ? 0 : at(&v.effects);
            equal &= prove_pieces<draw_image>(c, original);
            c.r = entry;
        }
        g_watched = outer;
        g_only_watched = only_watched;
    }
    return prove_pieces<draw_image>(c, original) && equal;
}

// Everything that drawing the objects reads or writes, besides areas and images.
struct Stage {
    std::vector<uint8_t> bytes;
    static constexpr struct { addr where; uint32_t size; } kParts[] = {{0x47d6e8, 256 * sizeof(Object)}, {0x47c6f8, 32 * 15}, {0x469570, 50 * sizeof(Area)}, {0x5124c1, 3}};
    void save() { bytes.clear(); for (const auto& p : kParts) bytes.insert(bytes.end(), ptr<uint8_t>(p.where), ptr<uint8_t>(p.where) + p.size); }
    void restore() const { size_t n = 0; for (const auto& p : kParts) { std::memcpy(ptr(p.where), &bytes[n], p.size); n += p.size; } }
};
Stage g_stage, g_our_stage;
bool prove_stage(guest::Call& c, addr original) {
    g_stage.save();
    const bool same_pieces = prove_pieces<draw_all_objects>(c, original, [] { g_our_stage.save(); g_stage.restore(); });
    Stage theirs;
    theirs.save();
    if (theirs.bytes == g_our_stage.bytes) return same_pieces;
    if (static int told = 0; told++ < 10) {
        const auto [a, b] = std::ranges::mismatch(theirs.bytes, g_our_stage.bytes);
        const size_t n = size_t(a - theirs.bytes.begin());
        log::error(log::Cat::Simulation, "after drawing, object {} differs at {:#x}: {:#x} instead of {:#x}", n / sizeof(Object), n % sizeof(Object), *b, *a);
    }
    return false;
}
// More objects than play has, near each other and often on the same line, with every kind of light and covering.
void invent_stage(Random& random) {
    std::vector<int> used, free, areas;
    for (int n = 0; n < 256; ++n) (object(n).used ? used : free).push_back(n);
    for (int n = 0; n < 200; ++n) if (area(n).used && area(n).solid) areas.push_back(n);
    if (used.empty()) return;
    for (int more = random(0, 50); more > 0 && !free.empty(); --more, free.pop_back()) {
        object(free.back()) = object(used[size_t(random(0, int(used.size()) - 1))]);
        used.push_back(free.back());
    }
    const auto some_area = [&] { return areas[size_t(random(0, int(areas.size()) - 1))]; };
    for (const int n : used) {
        Object& o = object(n);
        o.x = std::max(0, camera_x() + random(-60, 700)) + random(0, 3) / 4.0;
        o.y = std::max(0, camera_y() + random(-5, 35) * 16) + random(0, 3) / 4.0;
        o.z = random.once_in(2) ? 0 : random(0, 300) / 2.0;
        o.has_mask = !areas.empty() && random.once_in(3);
        if (o.has_mask) o.mask_area = uint16_t(some_area());
        o.alpha = int8_t(random(0, 3)); o.shadow_disabled = random.once_in(4);
        for (uint8_t& l : o.own_light) l = uint8_t(random.once_in(2) ? 0 : random(0, 255));
        for (uint8_t& l : o.light_scale) l = uint8_t(random.once_in(2) ? 255 : random(0, 255));
        o.x_offset = int16_t(random(-20, 20)); o.y_offset = int16_t(random(-20, 20));
        o.draws_blue = random.once_in(5); o.blue_offset = uint16_t(random(0, 60));
    }
    for (addr l = 0x47c6f8; l < 0x47c6f8 + 32 * 15; l += 15) {
        ref<uint32_t>(l) = random.once_in(4);
        ref<uint16_t>(l + 4) = uint16_t(std::max(0, camera_x() + random(-100, 740))); ref<uint16_t>(l + 6) = uint16_t(std::max(0, camera_y() + random(-100, 580)));
        ref<uint16_t>(l + 8) = uint16_t(random(0, 100));
        for (addr k = 10; k < 13; ++k) ref<uint8_t>(l + k) = uint8_t(random(0, 255));
        ref<uint16_t>(l + 13) = uint16_t(random(1, 400));
    }
    for (addr k = 0; k < 3; ++k) ref<uint8_t>(0x5124c1 + k) = uint8_t(random(0, 255));
    if (!areas.empty()) for (int n = 0; n < 5; ++n) {
        Area& a = ref<Area>(0x469570 + addr(random(0, 49)) * addr(sizeof(Area)));
        a = area(some_area());
        a.bottom = int16_t(random(0, 50)); a.top = int16_t(random(20, 200));
        for (int k = 0; k < 3; ++k) a.mask[k] = uint8_t(random(0, 255));
    }
}
bool prove_objects(guest::Call& c, addr original) {
    bool equal = true;
    if (static int stages = 0; object(0).used && stages < 400) {   // a few with every picture, because objects and camera change
        Random random;
        random.bits.seed(uint32_t(stages + 1));
        Stage real;
        real.save();
        const guest::Regs entry = c.r;
        const bool only_watched = std::exchange(g_only_watched, true);
        for (int n = 0; n < 8; ++n, ++stages) {
            invent_stage(random);
            equal &= prove_stage(c, original);
            real.restore();
            c.r = entry;
        }
        g_only_watched = only_watched;
    }
    return prove_stage(c, original) && equal;
}

// Goes with them: 0x402028 0x402084 0x402130 0x402198 0x4021e4 0x4028d8 0x402924 0x40296a 0x4029fa 0x40e140 0x430378 0x430420
// 0x430468 0x431350
constexpr Function kFunctions[] = {
    {.where = 0x431744, .name = "empty the picture", .run = [](guest::Call&) { reset(); }, .prologue = 5, .result = 0,
     .prove = [](guest::Call& c, addr original) { c.r.eax = guest::call_with(original, c.r); reset(); try_piles(); return true; }, .shown_by = 0x4315e4},
    {.where = 0x4304a8, .name = "put a piece into the picture", .run = [](guest::Call& c) { insert(c.args); }, .prologue = 7, .stack_arguments = 3, .result = 0,
     .prove = [](guest::Call& c, addr original) { if (g_watched) g_watched->push_back({int16_t(c.args[0]), int16_t(c.args[1]), piece_at(c.args[2])});
         if (g_only_watched) return true;
         insert(c.args); c.r.eax = guest::call_with(original, c.r, {c.args[0], c.args[1], c.args[2]}); return true; }, .shown_by = 0x4315e4},
    {.where = 0x4315e4, .name = "paint the picture", .run = [](guest::Call&) { paint(); }, .prologue = 6, .result = 0, .prove = prove_paint},
    {.where = 0x430960, .name = "draw an image", .run = draw_image, .prologue = 6, .result = 0, .prove = prove_image},
    {.where = 0x430910, .name = "draw an image as it is", .run = draw_plain,
     .prologue = 5, .result = 0, .prove = [](guest::Call& c, addr original) { return prove_pieces<draw_plain>(c, original); }},
    {.where = 0x401b64, .name = "draw the map in front of an object", .run = draw_mask, .prologue = 7, .stack_arguments = 5, .result = 0, .prove = [](guest::Call& c, addr original) {
         tell([&](Listener& l) { l.map_in_front(ref<Mask>(c.args[0]), int32_t(c.args[1]), int32_t(c.args[2]), int32_t(c.args[3]), int32_t(c.args[4])); });
         return prove_pieces<draw_mask, 5>(c, original);
     }},
    {.where = 0x40dea4, .name = "area in front of a point", .run = [](guest::Call& c) { c.r.eax = in_front(ref<Area>(c.r.eax), int32_t(c.r.edx), int32_t(c.r.ebx)); }, .prologue = 6,
     .vary = [](std::mt19937& r, guest::Regs& regs) {
         const Area& a = ref<Area>(regs.eax);
         regs.edx = uint32_t(int32_t(a.x0) - 20 + int32_t(r() % uint32_t(a.x1 - a.x0 + 40))); regs.ebx = uint32_t(int32_t(a.y0) - 20 + int32_t(r() % uint32_t(a.y1 - a.y0 + 40)));
     }},
    {.where = 0x40fe78, .name = "object on the screen", .run = [](guest::Call& c) { c.r.eax = on_screen(ref<Object>(c.r.eax)); }, .prologue = 6,
     .vary = [](std::mt19937& r, guest::Regs& regs) {
         Object& o = ref<Object>(regs.eax);
         o.x = camera_x() - 300 + double(r() % 5000) / 4; o.y = camera_y() - 300 + double(r() % 5000) / 4; o.z = r() % 200;
         o.x_offset = int16_t(int(r() % 41) - 20); o.y_offset = int16_t(int(r() % 41) - 20); o.shadow_disabled = r() % 2;
     }},
    {.where = 0x40e004, .name = "draw what stands in front of an image", .run = draw_in_front, .prologue = 6, .stack_arguments = 4, .callee_pops = true, .result = 0, .prove = [](guest::Call& c, addr original) { return prove_pieces<draw_in_front, 4>(c, original); }},
    {.where = 0x410130, .name = "draw all objects", .run = draw_all_objects, .prologue = 6, .result = 0, .prove = prove_objects},
    {.where = 0x42b590, .name = "draw the map", .run = draw_map, .prologue = 7, .prove = [](guest::Call& c, addr original) {
         tell([&](Listener& l) { l.map_begins(int32_t(c.r.eax), int32_t(c.r.edx), ref<Map>(c.r.ebx)); });
         const bool equal = prove_pieces<draw_map>(c, original);
         tell([](Listener& l) { l.map_ends(); });
         return equal;
     }},
};
} // namespace

void draw_level_map(int x, int y, const Map& map) { draw_map(x, y, map); }
void draw_level_objects() { draw_objects(kPainter); }
void paint_picture() { paint(); }
void empty_picture() { reset(); }
Functions drawing() { return listed<kFunctions>(); }
} // namespace ijh::port
