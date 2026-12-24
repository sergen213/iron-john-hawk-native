#include "port/collision.h"
#include "port/port.h"
#include <algorithm>
#include <cmath>

namespace ijh::port {
namespace {
constexpr double kSoon = 0.01;            // no contact is found earlier than this ...
constexpr double kBefore = -0.01;         // ... and movement ends this much before it, so that nothing gets stuck

struct Vector { double x, y; };
// Turns so that the direction (cosine, sine) becomes the x axis, for the opposite sign of `sine`.
Vector turn(Vector v, double cosine, double sine) { return {v.x * cosine - v.y * sine, v.y * cosine + v.x * sine}; }

} // namespace
bool inside(const Area& a, int16_t x, int16_t y) {
    if (x <= a.x0 || x >= a.x1 || y <= a.y0 || y >= a.y1) return false;
    bool odd = false;                     // number of sides above the point
    for (int n = 0; n < a.corner_count; ++n) {
        const Corner from = a.corners[n], to = a.corners[n == a.corner_count - 1 ? 0 : n + 1];
        if ((from.x <= x) == (to.x <= x)) continue;
        if (to.y > y && from.y >= y) continue;
        if (to.y < y && from.y <= y) odd = !odd;
        else if (y > int16_t(x - from.x) * a.slopes[n] + from.y) odd = !odd;
    }
    return odd;
}

namespace {
// The object keeps only the movement along one axis of the turned system, in which `step` is given.
enum class Keep { X, Y };
Response slide(const Object& o, Vector step, double cosine, double sine, Keep keep = Keep::Y) {
    Response r{};
    if (o.contacts <= kMostContacts) {
        const auto only = [&](Vector v) { return keep == Keep::X ? Vector{v.x, 0} : Vector{0, v.y}; };
        const Vector velocity = turn({o.velocity[0], o.velocity[1]}, cosine, -sine);
        const Vector along = turn(only(step), cosine, sine), kept = turn(only(velocity), cosine, sine);
        r.step[0] = along.x; r.step[1] = along.y;
        r.velocity[0] = kept.x; r.velocity[1] = kept.y;
    }
    r.step[2] = o.step[2];
    r.velocity[2] = o.velocity[2];
    return r;
}
void put(Response& to, const Response& from) {  // leaves what other kinds of contact have left in on_top
    std::copy_n(from.step, 3, to.step); std::copy_n(from.velocity, 3, to.velocity);
    to.slides = 1;
}
} // namespace
void touch_object(Object& a, Object& b, Contact& found) {
    const double b_top = b.z + b.step[2];
    if (a.z + a.step[2] + a.height < b_top) return;
    if (a.z + b.step[2] > b.height + b_top) return;             // as in the original: the first height with the second one's step
    const Vector way{b.x - a.x, b.y - a.y};
    const double square = way.x * way.x + way.y * way.y;
    if (1 > square) return;
    const double scale = 1 / std::sqrt(square), cosine = way.x * scale, sine = way.y * scale;
    const double distance = turn(way, cosine, -sine).x;
    const Vector step_a = turn({a.step[0], a.step[1]}, cosine, -sine), step_b = turn({b.step[0], b.step[1]}, cosine, -sine);
    const double closing = step_a.x - step_b.x;
    if (closing < 0.001) return;
    const double time = std::max((distance - (a.radius + b.radius)) / closing, kSoon);
    if (time >= found.time) return;
    a.still = b.still = 0;
    found.kind = Contact::WithObject;
    found.time = time + kBefore;
    found.first.value = guest::to_guest(&a); found.second.value = guest::to_guest(&b);
    put(found.first_response, slide(a, step_a, cosine, sine));
    put(found.second_response, slide(b, step_b, cosine, sine));
}

namespace {
// On, below or above an area whose outline the object is in.
void touch_level(const Area& a, const Object& o, Contact& found) {
    const auto stop = [&](double time, double rise) {
        found.kind = Contact::WithArea;
        found.time = time;
        found.area.value = guest::to_guest(&a); found.object.value = guest::to_guest(&o);
        std::copy_n(o.step, 2, found.response.step); std::copy_n(o.velocity, 2, found.response.velocity);
        found.response.step[2] = rise; found.response.velocity[2] = 0;
    };
    const auto land = [&](double time, double rise) { stop(time, rise); found.response.on_top = 1; found.response.slides = 0; };
    const double z = o.z, rise = o.step[2], left = 1 - step_elapsed();
    if (z >= a.bottom && z <= a.top && left * rise < a.top - z) {     // within it: up to its top in what is left of the step
        land(0, (a.top - z) / left);
    } else if (o.velocity[2] < 0) {
        if (z < a.top || z + rise > a.top) return;
        const double time = std::abs(rise) > 0.01 ? std::max((z - a.top) / -rise, kSoon) : kSoon;
        if (time < found.time) land(time + kBefore, 0);
    } else {
        if (z + o.height > a.bottom || z + rise + o.height < a.bottom) return;
        if (o.floor != -1 && area(o.floor).top > z) return;
        const double time = std::abs(rise) > 0.01 ? std::max((a.bottom - (o.height + z)) / rise, 0.1) : 0.1;
        if (time < found.time) stop(time - 0.1, 0);                   // on_top and slides stay as they were
    }
}
} // namespace
void touch_area(Area& a, Object& o, Contact& found) {
    if (std::abs(o.step[2]) < 0.01 && o.step[2] != 0) o.step[2] = 0;
    if (!o.used || !a.used || !a.solid || a.corner_count <= 2) return;
    const int reach_x = std::abs(int(o.step[0])) + o.radius, reach_y = std::abs(int(o.step[1])) + o.radius;
    if (a.x0 - reach_x >= o.x || a.x1 + reach_x <= o.x || a.y0 - reach_y >= o.y || a.y1 + reach_y <= o.y) return;
    if (inside(a, int16_t(int(o.x)), int16_t(int(o.y)))) { touch_level(a, o, found); return; }

    const double z = o.z + o.step[2];
    if (o.still || a.bottom > o.height + z || a.top < z || climb_height() > a.top - o.z) return; // it steps up on low ones
    const Vector step{o.step[0], o.step[1]};
    const auto meet = [&](double time, const Response& response) {
        found.kind = Contact::WithArea;
        found.time = time;
        found.area.value = guest::to_guest(&a); found.object.value = guest::to_guest(&o);
        put(found.response, response);
    };
    for (int n = 0; n < a.corner_count; ++n) {
        const Corner from = a.corners[n], to = a.corners[n == a.corner_count - 1 ? 0 : n + 1];
        {   // The side, seen from its middle and turned so that it lies along the x axis.
            const double half = std::max(a.lengths[n] * 0.5, 0.01), scale = 1 / half;
            const Vector middle{double((from.x + to.x) / 2), double((from.y + to.y) / 2)};
            const double sine = (from.y - middle.y) * scale, cosine = (middle.x - from.x) * scale;
            const Vector place = turn({o.x - middle.x, o.y - middle.y}, cosine, sine), going = turn(step, cosine, sine);
            if (going.y < -0.01 && place.y > 0) {
                const auto beside = [&](double x) { return std::abs(int(x)) > half; };
                double time = 0;
                if (o.radius < place.y || beside(place.x)) {
                    time = (place.y - o.radius) / -going.y;
                    if (beside(time * going.x + place.x) || time < 0) time = 100;
                }
                if (time < found.time) { meet(time, slide(o, going, cosine, -sine, Keep::X)); found.response.on_top = 0; }
            }
        }
        // The corner, turned so that the object lies on the x axis before it.
        const Vector way{o.x - from.x, o.y - from.y};
        const double scale = 1 / std::max(std::sqrt(way.x * way.x + way.y * way.y), 1.0);
        const double sine = way.y * scale, cosine = -way.x * scale;
        const double place = turn(way, cosine, sine).x;
        const Vector going = turn(step, cosine, sine);
        if (going.x < 0.01 || place >= 0) continue;
        const double time = std::max((-place - o.radius) / going.x, kSoon);
        if (time >= found.time) continue;
        o.still = 0;
        meet(time + kBefore, slide(o, going, cosine, -sine));         // on_top stays as it was
    }
}

namespace {
int in(std::mt19937& random, int from, int to) { return int(random() % uint32_t(to - from + 1)) + from; }
double fine(std::mt19937& random, int from, int to) { return in(random, from * 1000, to * 1000) / 1000.0; }

// An outline of three to eight corners, with sides that also run straight up and across.
void draw_outline(std::mt19937& random, Area& a) {
    a.corner_count = uint8_t(in(random, 3, 8));
    a.x0 = a.y0 = 32767; a.x1 = a.y1 = -32768;
    for (int n = 0; n < a.corner_count; ++n) {
        Corner& c = a.corners[n];
        c = {int16_t(in(random, 0, 12) * 25), int16_t(in(random, 0, 12) * 25)};
        a.x0 = std::min(a.x0, c.x); a.x1 = std::max(a.x1, c.x); a.y0 = std::min(a.y0, c.y); a.y1 = std::max(a.y1, c.y);
    }
    for (int n = 0; n < a.corner_count; ++n) {
        const Corner from = a.corners[n], to = a.corners[(n + 1) % a.corner_count];
        a.slopes[n] = to.x == from.x ? 0 : double(to.y - from.y) / (to.x - from.x);
        a.lengths[n] = uint16_t(std::hypot(to.x - from.x, to.y - from.y));
    }
}
void vary_point(std::mt19937& random, guest::Regs& r) {
    draw_outline(random, ref<Area>(r.eax));
    const int grid = in(random, 0, 1) ? 25 : 1;                   // often exactly at the height of a corner
    r.edx = uint32_t(in(random, -10, 310) / grid * grid); r.ebx = uint32_t(in(random, -10, 310) / grid * grid);
}
void vary_objects(std::mt19937& random, guest::Regs& r) {
    Object& a = ref<Object>(r.eax);
    Object& b = ref<Object>(r.edx);
    for (Object* o : {&a, &b}) {
        o->x = fine(random, 500, 560); o->y = fine(random, 500, 560); o->z = in(random, 0, 2) ? 0 : fine(random, 0, 80);
        for (double& v : o->step) v = in(random, 0, 4) ? fine(random, -40, 40) : 0;
        for (double& v : o->velocity) v = in(random, 0, 4) ? fine(random, -40, 40) : 0;
        o->radius = uint16_t(in(random, 1, 40)); o->height = uint16_t(in(random, 1, 90));
        o->contacts = uint16_t(in(random, 0, 4)); o->still = uint32_t(in(random, 0, 1));
    }
    if (!in(random, 0, 9)) { b.x = a.x + in(random, 0, 1); b.y = a.y; }
    ref<Contact>(r.ebx).time = fine(random, 0, 2);
}

// Mostly close to the outline and to the heights of the area, since that is where the cases part.
void vary_area(std::mt19937& random, guest::Regs& r) {
    Area& a = ref<Area>(r.eax);
    Object& o = ref<Object>(r.edx);
    draw_outline(random, a);
    a.used = a.solid = 1;
    a.bottom = int16_t(in(random, 0, 3) * 20); a.top = int16_t(a.bottom + in(random, 0, 100));
    const Corner& c = a.corners[in(random, 0, a.corner_count - 1)];
    const int away = in(random, 0, 1) ? 30 : 150;
    o.x = c.x + fine(random, -away, away); o.y = c.y + fine(random, -away, away);
    const int level = in(random, 0, 3);
    o.height = uint16_t(in(random, 1, 90));
    o.z = level == 0 ? a.top : level == 1 ? a.bottom - o.height : level == 2 ? fine(random, 0, 160) : a.top + fine(random, -5, 5);
    for (double& v : o.step) v = in(random, 0, 5) ? fine(random, -40, 40) : fine(random, -1, 1) / 50;
    for (double& v : o.velocity) v = in(random, 0, 4) ? fine(random, -40, 40) : 0;
    o.radius = uint16_t(in(random, 1, 40)); o.contacts = uint16_t(in(random, 0, 4)); o.still = in(random, 0, 7) == 0;
    o.floor = int16_t(in(random, 0, 1) ? -1 : in(random, 0, 199));
    step_elapsed() = in(random, 0, 1) ? 0 : fine(random, 0, 1) * 0.9;
    ref<Contact>(r.ebx).time = fine(random, 0, 2);
}

constexpr Function kFunctions[] = {
    {.where = 0x40e20c, .name = "point inside an area", .run = [](guest::Call& c) { c.r.eax = inside(ref<Area>(c.r.eax), int16_t(c.r.edx), int16_t(c.r.ebx)); }, .prologue = 6, .vary = vary_point},
    {.where = 0x41554c, .name = "contact with an area", .run = [](guest::Call& c) { touch_area(ref<Area>(c.r.eax), ref<Object>(c.r.edx), ref<Contact>(c.r.ebx)); },
     .prologue = 6, .result = 0, .output = [](const guest::Call& c) { return Function::Output{c.r.ebx, sizeof(Contact)}; }, .vary = vary_area},
    {.where = 0x4164c0, .name = "contact of two objects", .run = [](guest::Call& c) { touch_object(ref<Object>(c.r.eax), ref<Object>(c.r.edx), ref<Contact>(c.r.ebx)); },
     .prologue = 6, .result = 0, .output = [](const guest::Call& c) { return Function::Output{c.r.ebx, sizeof(Contact)}; }, .vary = vary_objects},
};
} // namespace

std::span<const Function> collision() { return kFunctions; }
} // namespace ijh::port
