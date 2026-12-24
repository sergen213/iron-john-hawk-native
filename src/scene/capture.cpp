#include "core/log.h"
#include "enhance/key.h"
#include "runtime/guest.h"
#include "scene/replay.h"
#include "win32/host.h"
#include <algorithm>
#include <atomic>
#include <mutex>
#include <unordered_map>
#include <utility>

namespace ijh::scene {
using namespace guest;
namespace {
// ---- the program's data -----------------------------------------------------------------------------------------
constexpr addr kObjects = 0x47d6e8, kObjectsEnd = 0x4c12e8;       // 256 objects
constexpr uint32_t kObjectSize = 0x43c, kLightTable = 0x20b;
constexpr addr kClasses = 0x471fc4;                               // animations of an object class; 0x29d bytes each
constexpr addr kLights = 0x47c6f8;                                // 32 point lights of 15 bytes
constexpr addr kAmbient = 0x5124c1, kLevel = 0x51246c;
constexpr addr kFirstPictures = 0x512404;                        // below 2: the first pictures of a level go to another buffer
#pragma pack(push, 1)
struct Surface { uint32_t type; int32_t w, h, origin_x, origin_y; uint32_t unused[3]; uint32_t bytes; addr data, palette; };
struct Effects { uint16_t flags; uint32_t mix; uint16_t mix_flags; uint32_t mirrored, unused; uint32_t scan; uint16_t scan_row, dx, dy; addr table; };
struct Map { uint32_t used; uint16_t tile_w, tile_h, columns, rows; addr cells; };
struct PointLight { uint32_t used; uint16_t x, y, z; uint8_t r, g, b; uint16_t range; };
struct Mask { uint8_t used; uint16_t x0, y0, x1, y1; uint32_t unused; addr rows, runs; }; // inside a collision area, at 0x2af
#pragma pack(pop)
static_assert(sizeof(Mask) == 0x15);
static_assert(sizeof(Surface) == 0x2c && sizeof(Effects) == 0x1e && sizeof(PointLight) == 15);

std::atomic<bool> g_enabled{false}, g_checking{false};
std::shared_ptr<Scene> g_scene;                                   // being captured; guest thread only
bool g_in_tiles = false, g_complete = false;
addr g_tiles = 0, g_blit = 0, g_display = 0, g_cover = 0, g_draw = 0;
Pointer g_pointer;                                                // drawn since the last picture was shown; guest thread only
constexpr addr kPointer = 0x46935c;                               // its surface; its place in 16 bits, and where it may go:
constexpr addr kPointerX = 0x4693c4, kPointerY = 0x4693c0, kLeft = 0x4693cc, kRight = 0x4693ca, kTop = 0x4693c8, kBottom = 0x4693c6;
addr g_tile_pitch = 0;                                            // read by the patched mask painter
std::vector<uint16_t> g_before;                                   // the picture before the scripts drew on it
std::vector<uint8_t> g_overlay_mask;                              // display pixels of the last picture
std::vector<uint16_t> g_overlay_last;
std::mutex g_check_mutex;
Check g_check;

using enhance::hash;
uint32_t from_555(uint16_t v) { const auto w = [](uint32_t c) { return c << 3 | c >> 2; }; return w(v >> 10 & 31) | w(v >> 5 & 31) << 8 | w(v & 31) << 16 | 0xff000000u; }
uint32_t from_565(uint16_t v) { const uint32_t r = v >> 11, g = v >> 5 & 63, b = v & 31; return (r << 3 | r >> 2) | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2) << 16 | 0xff000000u; }

// Decodes the five kinds of surfaces the blitter knows. Runs of the coded kinds never leave their row in valid data.
std::shared_ptr<Image> decode(const Surface& s, const uint16_t* palette, bool palette_555) {
    auto image = std::make_shared<Image>();
    Image& i = *image;
    i.w = s.w; i.h = s.h; i.shadow = s.type == 5; i.five_bits = palette_555;
    i.rgba.assign(size_t(s.w) * size_t(s.h), 0);
    const uint8_t* p = ptr<uint8_t>(s.data);
    const uint8_t* const end = p + s.bytes;
    if (s.type <= 2) {
        for (size_t k = 0; k < i.rgba.size(); ++k) i.rgba[k] = from_565(reinterpret_cast<const uint16_t*>(p)[k]);
        return image;
    }
    const auto put = [&](int y, int x, uint32_t v) { if (x >= 0 && x < s.w) i.rgba[size_t(y) * size_t(s.w) + size_t(x)] = v; };
    for (int y = 0; y < s.h && p < end; ++y)
        for (int x = 0; x < s.w && p < end;) {
            if (s.type == 3) {
                const auto word = [&](int k) { uint16_t v; std::memcpy(&v, p + k * 2, 2); return v; };
                const uint16_t op = word(0), n = word(1);
                if (op == 0x29a) p += 2;
                else if (op == 0) { x += n; p += 4; }
                else if (op == 1) { for (int k = 0; k < n; ++k) put(y, x + k, from_565(word(2 + k))); x += n; p += 4 + n * 2; }
                else if (op == 2) { for (int k = 0; k < n; ++k) put(y, x + k, from_565(word(2))); x += n; p += 6; }
                else return image;
            } else if (s.type == 5) {
                x += p[0];
                for (int k = 0; k < p[1]; ++k) put(y, x + k, 0xff000000u);
                x += p[1]; p += 2;
            } else { // 4 and 6
                const int op = p[0] & 3;
                const int n = op & 1 ? p[1] | p[2] << 8 : p[1];
                p += op & 1 ? 3 : 2;
                if (op >= 2) { for (int k = 0; k < n; ++k) { const uint16_t v = palette[p[k]]; put(y, x + k, palette_555 ? from_555(v) : from_565(v)); } p += n; }
                x += n;
            }
        }
    return image;
}

// Surfaces move in the program's cache, so contents decide. Hashing costs well under a millisecond per picture.
std::unordered_map<uint64_t, std::shared_ptr<Image>> g_images;
ImagePtr image_of(const Surface& s, const uint16_t* palette, bool palette_555) {
    if (s.w <= 0 || s.h <= 0 || s.w > 4096 || s.h > 4096 || !s.data || s.type < 1 || s.type > 6) return nullptr;
    const bool coded = s.type == 4 || s.type == 6;
    if (coded && !palette) return nullptr;
    const size_t bytes = s.type <= 2 ? size_t(s.w) * size_t(s.h) * 2 : s.bytes;
    const uint64_t key = enhance::picture_key(s.type, s.w, s.h, ptr(s.data), bytes, coded ? palette : nullptr, palette_555);
    auto& slot = g_images[key];
    if (!slot) { slot = decode(s, palette, palette_555); slot->key = key; }
    return slot;
}

bool g_passing[32];                                               // light slots that were free when the level began
uint32_t g_serials[256];
int g_ages[256];                                                  // pictures since the object appeared
bool g_alive[256];
// Shadows do not name their object. They lie where it stands, on the floor below it: at its x, and between its own height
// and that of the map's plane.
int object_at(int map_x, int map_y) {
    int best = -1;
    double nearest = 1e9;
    for (int n = 0; n < 256; ++n) {
        const addr o = kObjects + addr(n) * kObjectSize;
        if (!ref<uint32_t>(o)) continue;
        const double x = ref<double>(o + 0x0c), y = ref<double>(o + 0x14), z = ref<double>(o + 0x1c);
        if (std::abs(x - map_x) > 1.5 || map_y < y - z - 3) continue;
        if (const double d = std::abs(map_y - (y - z)); d < nearest) { nearest = d; best = n; }
    }
    return best;
}

// void 0x42b590(eax camera x, edx camera y, ebx map)
void on_tiles(Call& c) {
    const Map& m = ref<Map>(c.r.ebx);
    ref<uint32_t>(g_tile_pitch) = m.tile_w * 2u;
    if (!g_enabled) { c.r.eax = call_with(g_tiles, c.r); return; }
    if (!ref<uint32_t>(kFirstPictures)) for (int n = 0; n < 32; ++n) g_passing[n] = !ref<PointLight>(kLights + addr(n) * 15).used;
    auto s = std::make_shared<Scene>();
    s->width = ref<uint16_t>(0x447050); s->height = ref<uint16_t>(0x447054);
    s->camera_x = int32_t(c.r.eax); s->camera_y = int32_t(c.r.edx);
    s->tile_w = m.tile_w; s->tile_h = m.tile_h; s->map_w = m.tile_w * m.columns; s->map_h = m.tile_h * m.rows;
    s->level = uint32_t(ref<uint16_t>(kLevel)) << 16 | uint16_t(c.r.ebx);
    s->tick = win32::clock_ticks(); s->time = win32::tick_time();
    g_scene = s; g_complete = false;
    if (g_images.size() > 6000) g_images.clear();                 // pictures in flight keep what they use
    for (int n = 0; n < 256; ++n) {
        const bool alive = ref<uint32_t>(kObjects + addr(n) * kObjectSize) != 0;
        if (alive && !g_alive[n]) { ++g_serials[n]; g_ages[n] = 0; }
        else ++g_ages[n];
        g_alive[n] = alive;
    }
    g_in_tiles = true;
    c.r.eax = call_with(g_tiles, c.r);
    g_in_tiles = false;
}

// void 0x42fe80(eax x, edx y, ebx surface, ecx unused). Its blitter (0x40120c) leaves out pure blue in surfaces of type 2.
void on_draw(Call& c) {
    if (c.r.ebx == kPointer && g_enabled && !g_checking) {
        const Surface& s = ref<Surface>(kPointer);
        static ImagePtr plain, cut;                               // the same one all the time
        if (auto image = s.type == 2 ? image_of(s, nullptr, false) : nullptr) {
            if (image != plain) {
                auto i = std::make_shared<Image>(*image);
                for (uint32_t& v : i->rgba) if (v == from_565(0x1f)) v = 0;
                i->key = hash(i->rgba.data(), i->rgba.size() * 4, uint64_t(i->w) << 32 | uint64_t(i->h));
                plain = std::move(image); cut = std::move(i);
            }
            g_pointer = {cut, -s.origin_x, -s.origin_y};
            return;
        }
    }
    c.r.eax = call_with(g_draw, c.r);
}

// byte* 0x430960(eax x, edx y, ebx surface, ecx effects)
void on_blit(Call& c) {
    if (g_scene) {
        const Surface& s = ref<Surface>(c.r.ebx);
        const int cx = g_scene->camera_x, cy = g_scene->camera_y;
        Sprite d;
        int x = int16_t(c.r.eax), y = int16_t(c.r.edx);
        const uint16_t* palette = ptr<uint16_t>(s.palette);
        bool palette_555 = false;
        uint32_t flags = 0;
        if (c.r.ecx) {
            const Effects& e = ref<Effects>(c.r.ecx);
            flags = e.flags | (e.mix ? e.mix_flags | 8u : 0u);
            d.mirrored = e.mirrored || flags & 2;
            x += int16_t(e.dx); y += int16_t(e.dy);
            if (e.scan) d.scan_row = int16_t(e.scan_row);
            if (e.table) {
                const addr object = e.table - kLightTable;
                if (object >= kObjects && object < kObjectsEnd) { // shaded copy of the animation's palette; take the original and the shade
                    d.object = int((object - kObjects) / kObjectSize);
                    const addr animations = ref<addr>(kClasses + ref<uint16_t>(object + 0x6a) * 0x29du);
                    const addr base = animations ? ref<addr>(animations + ref<uint16_t>(object + 0x70) * 0x80u + 0x7c) : 0;
                    if (base) { palette = ptr<uint16_t>(base); palette_555 = true; d.light = {ref<uint8_t>(object + 0x208), ref<uint8_t>(object + 0x209), ref<uint8_t>(object + 0x20a)}; }
                    else palette = ptr<uint16_t>(e.table);
                } else palette = ptr<uint16_t>(e.table);
            }
        }
        d.anchor_x = x; d.anchor_y = y;
        d.x = int16_t(x - s.origin_x); d.y = int16_t(y - s.origin_y);
        d.image = image_of(s, palette, palette_555);
        d.mix = !(flags & 8) ? (s.type == 5 ? Mix::Shadow : Mix::Opaque) : s.type == 5 ? Mix::Shadow : flags & 0x10 ? Mix::Add : Mix::Half;
        if (d.image && g_in_tiles) {
            d.tile_x = g_scene->tile_w ? (int(int16_t(c.r.eax)) + cx) / g_scene->tile_w : 0;
            d.tile_y = g_scene->tile_h ? (int(int16_t(c.r.edx)) + cy) / g_scene->tile_h : 0;
            g_scene->tiles.push_back(std::move(d));
        } else if (d.image) {
            if (d.object < 0) d.object = object_at(x + cx, y + cy);
            if (d.object >= 0) {
                const addr o = kObjects + addr(d.object) * kObjectSize;
                d.serial = g_serials[d.object]; d.age = g_ages[d.object];
                d.foot_x = int(ref<double>(o + 0x0c)) - cx; d.foot_y = int(ref<double>(o + 0x14) - ref<double>(o + 0x1c)) - cy;
                for (const auto& other : g_scene->sprites) if (other.object == d.object && other.image->shadow == d.image->shadow) ++d.part;
            }
            g_scene->sprites.push_back(std::move(d));
        }
    }
    c.r.eax = call_with(g_blit, c.r);
}

// Cuts the mask out of the map. The runs of a row alternate between shown and hidden, beginning with shown.
constexpr addr kMap = 0x50ed20, kTileNames = 0x50eb20, kGetBitmap = 0x4044f0, kReleaseBitmap = 0x4046e4;
ImagePtr scenery_of(const Mask& m) {
    const Map& map = ref<Map>(kMap);
    const int w = m.x1 - m.x0, h = m.y1 - m.y0, tw = map.tile_w, th = map.tile_h;
    if (w <= 0 || h <= 0 || !tw || !th || w > 8192 || h > 8192) return nullptr;
    const auto* rows = ptr<uint16_t>(m.rows);
    const auto* runs = ptr<uint8_t>(m.runs);
    const auto cell = [&](int cx, int cy) { return cx < map.columns && cy < map.rows ? ref<int16_t>(map.cells + addr(cy * map.columns + cx) * 4) : int16_t(0); };
    const uint64_t key = enhance::scenery_key({m.x0, m.y0, m.x1, m.y1, rows, runs}, tw, th, ref<uint16_t>(0x51246c), cell);
    auto& slot = g_images[key];
    if (slot) return slot;
    auto image = std::make_shared<Image>();
    image->w = w; image->h = h; image->key = key; image->scenery = true;
    image->rgba.assign(size_t(w) * size_t(h), 0xff000000u);
    for (int cy = m.y0 / th; cy <= (m.y1 - 1) / th; ++cy) for (int cx = m.x0 / tw; cx <= (m.x1 - 1) / tw; ++cx) {
        const int16_t v = cell(cx, cy);
        if (v < 1) continue;
        const uint32_t name = ref<uint16_t>(kTileNames + addr(v) * 2);
        const Surface& s = ref<Surface>(call(kGetBitmap, {name}));
        if (s.type <= 2 && s.data && s.w >= tw && s.h >= th)
            for (int y = std::max<int>(m.y0, cy * th); y < std::min<int>(m.y1, (cy + 1) * th); ++y)
                for (int x = std::max<int>(m.x0, cx * tw); x < std::min<int>(m.x1, (cx + 1) * tw); ++x)
                    image->rgba[size_t(y - m.y0) * size_t(w) + size_t(x - m.x0)] = from_565(ptr<uint16_t>(s.data)[size_t(y - cy * th) * size_t(s.w) + size_t(x - cx * tw)]);
        call(kReleaseBitmap, {name});
    }
    for (int y = 0; y < h; ++y) {
        const uint8_t* r = runs + rows[y];
        bool shown = true;
        for (int x = 0; x < w; shown = !shown) {
            const int n = *r++;
            if (!shown) for (int k = x; k < std::min(x + n, w); ++k) image->rgba[size_t(y) * size_t(w) + size_t(k)] &= 0xffffffu;
            x += n;
        }
    }
    slot = image;
    return slot;
}
// void 0x401b64(mask, x0, y0, x1, y1), arguments on the stack, map coordinates: the map in front of the sprite just drawn
void on_cover(Call& c) {
    if (g_scene) {
        const Mask& m = ref<Mask>(c.args[0]);
        Sprite d;
        const int x0 = std::max<int>(int32_t(c.args[1]), m.x0), y0 = std::max<int>(int32_t(c.args[2]), m.y0);
        const int x1 = std::min<int>(int32_t(c.args[3]), m.x1), y1 = std::min<int>(int32_t(c.args[4]), m.y1);
        if (x1 > x0 && y1 > y0 && (d.image = scenery_of(m))) {
            d.x = m.x0 - g_scene->camera_x; d.y = m.y0 - g_scene->camera_y;
            d.clip_x = x0 - g_scene->camera_x; d.clip_y = y0 - g_scene->camera_y; d.clip_w = x1 - x0; d.clip_h = y1 - y0;
            for (int k = int(g_scene->sprites.size()) - 1; k >= 0 && d.owner < 0; --k) if (!g_scene->sprites[size_t(k)].image->scenery) d.owner = k;
            g_scene->sprites.push_back(std::move(d));
        }
    }
    c.r.eax = call(g_cover, {c.args[0], c.args[1], c.args[2], c.args[3], c.args[4]});
}

// void 0x410e20(): the objects' display event, run on the finished world
void on_display(Call& c) {
    const auto back = win32::back_buffer();
    if (g_scene && ref<uint32_t>(kFirstPictures) == 2 && back.pixels && back.width == g_scene->width && back.height == g_scene->height) {
        const int w = back.width, h = back.height;
        g_before.resize(size_t(w) * size_t(h));
        for (int y = 0; y < h; ++y) std::memcpy(&g_before[size_t(y) * size_t(w)], back.pixels + ptrdiff_t(y) * back.pitch, size_t(w) * 2);
        for (int n = 0; n < 32; ++n) {
            const auto& l = ref<PointLight>(kLights + addr(n) * 15);
            if (l.used && std::getenv("IJH_DUMP")) log::info(log::Cat::Renderer, "LIGHT {} passing {} at {} {} {} rgb {} {} {} range {}", n, g_passing[n], l.x, l.y, l.z, l.r, l.g, l.b, l.range);
            if (!l.used) g_passing[n] = true;
            else g_scene->lights.push_back({n, g_passing[n], l.x - g_scene->camera_x, l.y - g_scene->camera_y, l.z, {l.r, l.g, l.b}, l.range});
        }
        g_scene->ambient = {ref<uint8_t>(kAmbient), ref<uint8_t>(kAmbient + 1), ref<uint8_t>(kAmbient + 2)};
        if (g_checking) {
            std::vector<uint16_t> ours;
            replay(*g_scene, ours);
            // The shadow routine (0x4027dc) swaps the first pixels of each span in pairs and may run over its end; the adding
            // one (0x402728) leaves out the first pixel and adds one too many at the end. Which spans there are depends on
            // everything drawn later, so the rectangles of such pictures are not compared.
            std::vector<uint8_t> shaded(size_t(w) * size_t(h));
            for (const auto& q : g_scene->sprites) if (q.image->shadow || q.mix == Mix::Add)
                for (int y = std::max(q.y, 0); y < std::min(q.y + q.image->h, h); ++y)
                    for (int x = std::max(q.x - 4, 0); x < std::min(q.x + q.image->w + 4, w); ++x) shaded[size_t(y) * size_t(w) + size_t(x)] = 1;
            uint64_t bad = 0;
            for (size_t k = 0, n = size_t(w) * size_t(h - 1); k < n; ++k) bad += !shaded[k] && ours[k] != g_before[k]; // the program blackens the last row
            std::lock_guard l(g_check_mutex);
            ++g_check.pictures; g_check.exact += bad == 0; g_check.worst = std::max(g_check.worst, bad);
            if (static int dumped = 0; bad && std::getenv("IJH_DUMP") && g_check.pictures % 20 == 5 && dumped++ < 6) {
                for (int which = 0; which < 2; ++which) {
                    FILE* f = std::fopen(std::format("{}/d{}{}.ppm", std::getenv("IJH_DUMP"), dumped, "ab"[which]).c_str(), "wb");
                    std::fprintf(f, "P6 %d %d 255\n", w, h);
                    for (uint16_t v : which ? g_before : ours) { const uint32_t c = from_565(v); std::fwrite(&c, 1, 3, f); }
                    std::fclose(f);
                }
                for (const auto& q : g_scene->sprites) log::debug(log::Cat::Renderer, "  {} {}x{} at {},{} mix {} obj {} light {},{},{} shadow {} mirror {}", q.image->key, q.image->w, q.image->h, q.x, q.y, int(q.mix), q.object, q.light[0], q.light[1], q.light[2], q.image->shadow, q.mirrored);
            }
            if (bad) log::debug(log::Cat::Renderer, "replay differs in {} pixels", bad);
        }
        g_complete = true;
    }
    c.r.eax = call_with(g_display, c.r);
}

void find_overlay(Scene& s, const uint8_t* pixels, int pitch) {
    const size_t n = size_t(s.width) * size_t(s.height);
    if (g_overlay_mask.size() != n) { g_overlay_mask.assign(n, 0); g_overlay_last.assign(n, 0); }
    int x0 = s.width, y0 = s.height, x1 = 0, y1 = 0;
    std::vector<uint8_t> mask(n);
    for (int y = 0; y < s.height; ++y) {
        const auto* row = reinterpret_cast<const uint16_t*>(pixels + ptrdiff_t(y) * pitch);
        const size_t at = size_t(y) * size_t(s.width);
        for (int x = 0; x < s.width; ++x) {
            const size_t k = at + size_t(x);
            // A display pixel that happens to match the world behind it is still display if it was so a picture ago.
            if (row[x] == g_before[k] && !(g_overlay_mask[k] && g_overlay_last[k] == row[x])) continue;
            mask[k] = 1; g_overlay_last[k] = row[x];
            x0 = std::min(x0, x); x1 = std::max(x1, x + 1); y0 = std::min(y0, y); y1 = std::max(y1, y + 1);
        }
    }
    g_overlay_mask.swap(mask);
    if (x1 <= x0) return;
    s.overlay = {x0, y0, x1 - x0, y1 - y0, std::vector<uint32_t>(size_t(x1 - x0) * size_t(y1 - y0))};
    for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
        const size_t k = size_t(y) * size_t(s.width) + size_t(x);
        if (g_overlay_mask[k]) s.overlay.rgba[size_t(y - y0) * size_t(x1 - x0) + size_t(x - x0)] = from_565(g_overlay_last[k]);
    }
}
} // namespace

void install() {
    g_tiles = hook(0x42b590, "draw tiles", &on_tiles, 0, 7);
    // The mask painter takes the width of the screen for that of a tile (0x401ee5); the original has both at 640.
    g_tile_pitch = alloc(4);
    ref<uint32_t>(g_tile_pitch) = 1280;
    const uint8_t before[] = {0x0f, 0xaf, 0x05, 0x48, 0x70, 0x44, 0x00};
    uint8_t after[7] = {0x0f, 0xaf, 0x05};
    std::memcpy(after + 3, &g_tile_pitch, 4);
    patch(0x401ee5, before, after);
    g_cover = hook(0x401b64, "paint mask", &on_cover, 0, 7);
    g_blit = hook(0x430960, "blit", &on_blit, 0, 6);
    g_display = hook(0x410e20, "draw display", &on_display, 0, 7);
    g_draw = hook(0x42fe80, "draw picture", &on_draw, 0, 6);
}
Pointer take_pointer() { return std::exchange(g_pointer, {}); }
Place pointer_place(double rest_x, double rest_y) {
    const auto waits = win32::waiting_motion();
    const auto at = [](addr place, addr low, addr high, double more) {
        const double from = ref<int16_t>(low), to = ref<int16_t>(high);
        return std::clamp(ref<int16_t>(place) + more, from, std::max(from, to));
    };
    return {at(kPointerX, kLeft, kRight, waits.x + rest_x), at(kPointerY, kTop, kBottom, waits.y + rest_y)};
}
void set_enabled(bool on) { g_enabled = on; }
void set_check(bool on) { g_checking = on; }
Check check() { std::lock_guard l(g_check_mutex); return g_check; }

ScenePtr take(const uint8_t* pixels, int pitch, int width, int height) {
    auto s = std::exchange(g_scene, nullptr);
    if (!s || !std::exchange(g_complete, false) || s->width != width || s->height != height) return nullptr;
    find_overlay(*s, pixels, pitch);
    return s;
}
} // namespace ijh::scene
