#include "port/data.h"
#include "port/port.h"
#include <algorithm>
#include <cstdlib>

namespace ijh::port {
namespace {
struct Point { int x, y; };
struct Extent { int before, after; };     // how much of the view lies before and after the point it follows

// The place on the map that the view follows: the first object, drawn towards the others.
Point followed_place(const View& v) {
    const auto place = [](const Object& o) { return Point{int(o.x), int(o.y - o.z)}; };
    const int half_w = v.width / 2, half_h = v.height / 2;
    Point at = place(*followed_object(0));
    int left = at.x - half_w, right = at.x + half_w, top = at.y - half_h, bottom = at.y + half_h;
    for (int n = 1; n < followed_count(); ++n) {
        const Object* const o = followed_object(n);
        if (!o) continue;
        const Point p = place(*o);
        if (p.x >= left && p.x <= right && p.y >= top && p.y <= bottom) {
            // Fits beside the ones before: into the middle, and those that follow have to fit as well.
            at = {(at.x + p.x) / 2, (at.y + p.y) / 2};
            left = std::max(left, p.x - half_w); right = std::min(right, p.x + half_w);
            top = std::max(top, p.y - half_h); bottom = std::min(bottom, p.y + half_h);
            continue;
        }
        // Too far away: it counts the less, the farther it is.
        const auto distance = [](int a, int b, int half) { const double d = std::abs(double(a - b)); return d < half ? 1.0 : d / half; };
        const double far = distance(at.x, p.x, half_w) * distance(at.y, p.y, half_h);
        const double weight = far * (far * far), share = 1 / (1 + weight);
        at = {int((at.x * weight + p.x) * share), int((at.y * weight + p.y) * share)};
    }
    return at;
}

// How far a barrier pushes the view away. `along` is the followed place in the direction of the barrier and `across` the
// other one. Beyond the ends of the barrier its influence shrinks, so that the view slides around them.
int push(const Barrier& b, int along, int across, Extent along_view, int room, int side) {
    if (b.from - along_view.after > along || b.to + along_view.before <= along) return 0;
    int gone = 0;
    if (along < b.from) gone = (b.from - along) * room / along_view.after;
    else if (along >= b.to) gone = (along - b.to) * room / along_view.before;
    const int distance = std::abs(b.at + side * gone - across), reach = room - gone;
    return distance < reach ? side * (reach - distance) : 0;
}

void move_camera() {
    const View v = view();
    const Extent wide{v.focus_x, v.width - v.focus_x}, high{v.focus_y, v.height - v.focus_y};
    const Point at = followed_object(0) ? followed_place(v) : Point{camera_x() + v.focus_x, camera_y() + v.focus_y};
    const Map& m = map();
    int shift_x = 0, shift_y = 0;
    for (int n = 0; n < m.barrier_count; ++n) {
        const Barrier& b = m.barriers[n];
        switch (b.side) {
        case Barrier::Left: shift_x += push(b, at.y, at.x, high, wide.before, 1); break;
        case Barrier::Right: shift_x += push(b, at.y, at.x, high, wide.after, -1); break;
        case Barrier::Top: shift_y += push(b, at.x, at.y, wide, high.before, 1); break;
        case Barrier::Bottom: shift_y += push(b, at.x, at.y, wide, high.after, -1); break;
        default: break;
        }
    }
    // The far edge comes last: on a map that is smaller than the view the camera gets a negative place.
    camera_x() = std::min(std::max(at.x + shift_x - v.focus_x, 0), m.tile_w * m.columns - v.width);
    camera_y() = std::min(std::max(at.y + shift_y - v.focus_y, 0), m.tile_h * m.rows - v.height);
}

// Objects near and far, on and between whole pixels, and barriers of all sides and lengths around them.
void vary(std::mt19937& random, guest::Regs&) {
    const auto in = [&](int from, int to) { return int(random() % uint32_t(to - from + 1)) + from; };
    const View v = view();
    const Map& m = map();
    const int w = m.tile_w * m.columns, h = m.tile_h * m.rows;
    ref<int32_t>(0x5123ec) = in(1, v.width - 1); ref<int32_t>(0x5123f4) = in(1, v.height - 1);
    camera_x() = in(-50, w); camera_y() = in(-50, h);
    const int followed = in(0, 4), spread = in(1, 3) * 400;
    const int x = in(0, w), y = in(0, h);
    ref<uint16_t>(0x51246e) = uint16_t(std::max(followed, 1));
    for (int n = 0; n < 4; ++n) {
        const addr place = 0x47d6e8 + addr(n) * addr(sizeof(Object));
        ref<addr>(0x512458 + addr(n) * 4) = n < followed && (!n || in(0, 5)) ? place : 0;
        Object& o = ref<Object>(place);
        o.x = x + in(-spread, spread) + in(0, 999) / 1000.0; o.y = y + in(-spread, spread) + in(0, 999) / 1000.0; o.z = in(0, 3) ? 0 : in(0, 90000) / 1000.0;
    }
    Map& changed = ref<Map>(0x50ed20);
    changed.barrier_count = uint16_t(in(0, 8));
    for (int n = 0; n < changed.barrier_count; ++n) {
        const int side = in(0, 4), from = in(0, side < 2 ? h : w);      // 4: no known side, has no effect
        changed.barriers[n] = {Barrier::Side(side), from, from + in(0, 900), side < 2 ? x + in(-700, 700) : y + in(-500, 500)};
    }
}

constexpr Function kFunctions[] = {
    {.where = 0x42a910, .name = "camera", .run = [](guest::Call&) { move_camera(); }, .prologue = 6, .result = 0, .vary = vary},
};
} // namespace

std::span<const Function> camera() { return kFunctions; }
} // namespace ijh::port
