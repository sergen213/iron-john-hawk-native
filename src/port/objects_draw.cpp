#include "port/objects_draw.h"
#include <algorithm>
#include <cstddef>
#include <tuple>
#include <vector>
#include "port/areas.h"
#include "port/collision.h"
#include "port/light.h"
#include "port/original_sort.h"

namespace ijh::port {
namespace {
constexpr int kAreas = 200, kLightAreas = 50, kLamps = 32, kObjects = 256;
constexpr uint16_t kHalf = 0x20;          // mixes without Piece::Adds; the bit itself means nothing

const resource::AnimationSet& animation_of(const Object& o) {
    return reinterpret_cast<const resource::AnimationSet*>(object_class(o.object_class).animations.get())[o.animation];
}
const Frame& frame_of(const Object& o) { return object_class(o.object_class).animations.get()[o.animation].frames[o.direction].get()[int(o.frame)]; }
const Effects& effects_of(const Object& o) { return *reinterpret_cast<const Effects*>(o.effects); }
static_assert(offsetof(Object, effects) == 0x41e && offsetof(Object, effects) + sizeof(Effects) == sizeof(Object));
bool may_hide(const Area& a) { return a.used && a.solid && !a.only_some; }

struct Drawn {                            // an image that waits for its turn
    int x, y, z;                          // of the object, for the order
    int left, top, anchor_x, anchor_y;    // on the screen
    const resource::Surface* image;
    int area;                             // the only one that may hide it; -1: any
    Effects effects;
    int right() const { return left + int(image->w); }
    int bottom() const { return top + int(image->h); }
    bool seen() const { return right() > 0 && left < view().width && bottom() > 0 && top < view().height; }
    bool overlaps(const Drawn& o) const { return right() > o.left && o.right() > left && bottom() > o.top && o.bottom() > top; }
};
void place_image(Drawn& d, const resource::Surface& image) {
    d.image = &image;
    d.left = d.anchor_x - image.origin_x; d.top = d.anchor_y - image.origin_y;
}

void add_shadow(const Object& o, std::vector<Drawn>& all) {
    const auto& set = animation_of(o);
    if (!set.shadow_numbers[o.direction] || o.shadow_disabled) return;
    uint16_t floor = 0;                   // the highest area below the object
    for (int n = 0; n < kAreas; ++n) {
        const Area& a = area(n);
        if (may_hide(a) && inside(a, int16_t(int(o.x)), int16_t(int(o.y))) && a.top > floor && a.top <= o.z) floor = uint16_t(a.top);
    }
    const int frame = int(o.frame);
    const int16_t* const place = set.shadow_places[o.direction].get()[frame];
    const ObjectClass& type = object_class(o.object_class);
    Drawn d{};
    d.anchor_x = place[0] + type.shadow_x + int(o.x) - camera_x();
    d.anchor_y = place[1] + type.shadow_y + int(o.y) - 1 - floor - camera_y();
    place_image(d, set.shadows.get()[set.shadow_numbers[o.direction].get()[frame]]);
    if (!d.seen()) return;
    d.x = int(o.x); d.y = int(o.y - 1); d.z = floor;
    d.effects.mixed = 1; d.effects.mix_flags = kHalf;
    d.area = o.has_mask ? o.mask_area : -1;
    all.push_back(d);
}
void add_pictures(const Object& o, std::vector<Drawn>& all) {
    for (const auto& action : frame_of(o).actions) {
        if (action.kind == Frame::Action::None) break;
        if (action.kind != Frame::Action::Picture) continue;
        const auto [flags, dx, dy, number] = std::tuple(action.values[0], action.values[1], action.values[2], uint16_t(action.values[3]));
        Drawn d{};
        d.anchor_x = int(o.x) - dx - camera_x();
        d.anchor_y = int(int(o.y) - dy - o.z - camera_y());
        place_image(d, animation_of(o).pictures.get()[number]);
        if (!d.seen()) continue;
        d.effects = effects_of(o);
        if (flags & 2) d.effects.mirrored = 1;
        d.x = int(o.x); d.y = int(o.y); d.z = int(o.z);
        const uint8_t alpha = uint8_t(o.alpha);
        if (alpha == 0) d.effects.mixed = 0;
        else if (alpha <= 2) { d.effects.mixed = 1; d.effects.mix_flags = alpha == 1 ? uint16_t(Piece::Adds) : kHalf; }
        d.effects.palette.value = addr(reinterpret_cast<uintptr_t>(o.lit_palette));
        d.area = o.has_mask ? o.mask_area : -1;
        all.push_back(d);
    }
}

// The light of the place, the object's own and that of the lamps. Each takes away a part of what is missing to full light.
void light_object(Object& o) {
    if (!animation_of(o).palette) return;
    const uint8_t* place = ptr<const uint8_t>(0x5124c1);
    for (int n = 0; n < kLightAreas; ++n) {
        const Area& a = light_area(n);
        if (!a.used || !a.solid || o.z > a.top || a.bottom > o.height + o.z) continue;
        if (inside(a, int16_t(int(o.x)), int16_t(int(o.y)))) { place = a.mask; break; }
    }
    uint32_t dark[3];                     // 0 to 255 * 255
    for (int c = 0; c < 3; ++c) dark[c] = uint32_t((255 - o.own_light[c]) * (255 - place[c]));
    for (int n = 0; n < kLamps; ++n) {
        const Lamp& l = lamp(n);
        if (!l.used) continue;
        const uint32_t distance = rough_distance(int(o.x - l.x), int(o.y - l.y), int(o.z - l.z)), range = l.range;
        if (distance > range * 5) continue;
        for (int c = 0; c < 3; ++c) dark[c] = (dark[c] & 0xffff) * (255 - uint8_t(l.color[c] * range / (distance + range))) >> 8;
    }
    uint8_t light[3];
    for (int c = 0; c < 3; ++c) {
        light[c] = uint8_t(255 - ((dark[c] & 0xffff) >> 8));
        if (o.light_scale[c] != 255) light[c] = uint8_t((o.light_scale[c] + 1) * light[c] >> 8);
    }
    if (std::ranges::equal(light, o.light)) return;
    std::ranges::copy(light, o.light);
    light_palette(o);
}

// Whether the area that hides `limited` also stands in front of `free`, which it does not hide.
bool belongs_before(const Drawn& free, const Drawn& limited) {
    const Area& a = area(limited.area);
    return a.top <= free.z || !in_front(a, free.x, free.y);
}
// By the place on the map. Then objects that only one area may hide move before and behind the others they overlap with, depending
// on where these stand relative to that area.
void put_in_order(std::vector<const Drawn*>& all) {
    sort_as_original(std::span(all), [](const Drawn* a, const Drawn* b) { return a->y - b->y; });
    const size_t n = all.size();
    for (size_t k = 0; k < n;) {
        const Drawn& free = *all[k];
        size_t moved = 1;
        if (free.area == -1) for (size_t from = n - 1, stop = k; from > stop; --from) {
            const Drawn& other = *all[from];
            if (other.area == -1 || !free.overlaps(other) || !belongs_before(free, other)) continue;
            std::rotate(all.begin() + ptrdiff_t(k), all.begin() + ptrdiff_t(from), all.begin() + ptrdiff_t(from) + 1);
            ++stop; ++moved; ++from;      // another one is in its place now
        }
        k += moved;
    }
    for (size_t k = n - 1;;) {
        const Drawn& free = *all[k];
        size_t moved = 1;
        if (free.area == -1) for (size_t from = 0, stop = k; from < stop;) {
            const Drawn& other = *all[from];
            if (other.area == -1 || !free.overlaps(other) || belongs_before(free, other)) { ++from; continue; }
            std::rotate(all.begin() + ptrdiff_t(from), all.begin() + ptrdiff_t(from) + 1, all.begin() + ptrdiff_t(k) + 1);
            --stop; ++moved;
        }
        if (k <= moved) break;
        k -= moved;
    }
}
} // namespace

uint32_t rough_distance(int x, int y, int z) {
    const auto together = [](uint32_t a, uint32_t b) { return std::max(a, b) + std::min(a, b) - std::min(a, b) / 2; };
    return together(together(uint32_t(std::abs(x)), uint32_t(std::abs(y))), uint32_t(std::abs(z)));
}

bool in_front(const Area& a, int x, int y) {
    Corner left = a.corners[0], right = a.corners[0];
    for (int k = 0; k < a.corner_count; ++k) {
        const Corner &p = a.corners[k], &q = a.corners[k + 1 < a.corner_count ? k + 1 : 0];
        if (p.x < left.x) left = p;
        else if (p.x > right.x) right = p;
        if (x >= p.x && x < q.x && (x - p.x) * a.slopes[k] + p.y >= y) return true;   // sides that go to the right are the lower ones
    }
    if (x < left.x) return left.y >= y;
    return x >= right.x && right.y >= y;
}

void draw_map_in_front(const Painter& paint, int x, int y, int z, int x0, int y0, int w, int h) {
    const int x1 = x0 + w, y1 = y0 + h;
    for (int n = 0; n < kAreas; ++n) {
        Area& a = area(n);
        Mask& m = reinterpret_cast<Mask&>(a.mask);
        if (!may_hide(a) || !m.there || a.top <= z || y > a.y1) continue;
        if (m.x1 < x0 || m.y1 < y0 || x1 <= m.x0 || m.y0 >= y1) continue;
        if (y <= a.y0 || in_front(a, x, y)) paint.map(m, x0, y0, x1, y1);
    }
}

bool on_screen(const Object& o) {
    int x0 = 1000000, y0 = 1000000, x1 = -1000000, y1 = -1000000;
    const auto add = [&](double x, double y, const resource::Surface& image) {
        const int left = int(x - camera_x()), top = int(y - camera_y());
        x0 = std::min(x0, left); y0 = std::min(y0, top);
        x1 = std::max(x1, left + int(image.w)); y1 = std::max(y1, top + int(image.h));
    };
    const auto& set = animation_of(o);
    for (const auto& action : frame_of(o).actions) {
        if (action.kind == Frame::Action::None) break;
        if (action.kind != Frame::Action::Picture) continue;
        const resource::Surface& image = set.pictures.get()[uint16_t(action.values[3])];
        add(o.x - action.values[1] + effects_of(o).dx - image.origin_x, o.y - o.z - action.values[2] + effects_of(o).dy - image.origin_y, image);
    }
    if (!o.shadow_disabled && set.shadow_numbers[o.direction]) {
        const int frame = int(o.frame);
        const int16_t* const place = set.shadow_places[o.direction].get()[frame];
        const ObjectClass& type = object_class(o.object_class);
        const resource::Surface& image = set.shadows.get()[set.shadow_numbers[o.direction].get()[frame]];
        // The original has the wrong sign for two of the heights here, unlike where it draws the shadow.
        add(place[0] + o.x + type.shadow_x - image.origin_x, place[1] + o.y - o.z - type.shadow_y + image.origin_y, image);
    }
    return x0 <= view().width && y0 <= view().height && x1 >= 0 && y1 >= 0;
}

void draw_objects(const Painter& paint) {
    static std::vector<Drawn> all;
    static std::vector<const Drawn*> order;
    all.clear(); order.clear();
    for (int n = 0; n < kObjects; ++n) {
        Object& o = object(n);
        if (!o.used || !on_screen(o)) continue;
        add_shadow(o, all);
        add_pictures(o, all);
        light_object(o);
    }
    if (all.empty()) return;
    for (const Drawn& d : all) order.push_back(&d);
    put_in_order(order);
    for (const Drawn* d : order) {
        paint.image(d->anchor_x, d->anchor_y, *d->image, d->effects);
        draw_map_in_front(paint, d->x, d->y, d->z, d->left + camera_x(), d->top + camera_y(), int(d->image->w), int(d->image->h));
    }
}
} // namespace ijh::port
