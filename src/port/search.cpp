#include "port/search.h"
#include <algorithm>
#include <cmath>
#include <vector>
#include "port/collision.h"
#include "port/original_sort.h"
#include "port/port.h"
#include "port/script_math.h"

namespace ijh::port {
namespace {
constexpr int kAreas = 200, kObjects = 256;
constexpr double kPi = 3.14159, kHalfPi = 1.570795, kTwoPi = 6.28318;   // as exact as the original has them
constexpr uint16_t kDrop = 200;
constexpr int kNoCrossing = 0x7fffffff;                                 // stands for a distance along a vertical line

int32_t times(int32_t a, int32_t b) { return int32_t(uint32_t(a) * uint32_t(b)); }
int half(int v) { return v / 2; }

// Whether an area's outline comes near the rectangle around a line. The original compares with unsigned 16 bit numbers.
bool near_line(const Area& a, int x0, int y0, int x1, int y1) {
    return a.x0 < uint16_t(std::max(x0, x1) + 1) && a.x1 >= uint16_t(std::min(x0, x1)) && a.y0 < uint16_t(std::max(y0, y1) + 1) && a.y1 >= uint16_t(std::min(y0, y1));
}
bool on_different_sides(int p, int q) { return (p || q) && !(p > 0 && q > 0) && !(p < 0 && q < 0); }

// Where a line x0, y0 - x1, y1 meets the side a - b of an area. Each number is how far one end lies above or below the other line.
struct Meeting {
    int dx, dy, side_x, side_y;
    int a_off, b_off, from_off, to_off;
    bool meets = false;
    Meeting(int x0, int y0, int x1, int y1, Corner a, Corner b) : dx(x1 - x0), dy(y1 - y0), side_x(b.x - a.x), side_y(b.y - a.y) {
        if (dx) {
            a_off = times(a.x - x0, dy) / dx + y0 - a.y; b_off = times(b.x - x0, dy) / dx + y0 - b.y;
            if (!on_different_sides(a_off, b_off)) return;
        } else {
            a_off = b_off = kNoCrossing;
            if (!on_different_sides(a.x - x0, b.x - x0)) return;
        }
        if (side_x) {
            from_off = times(x0 - a.x, side_y) / side_x + a.y - y0; to_off = times(x1 - a.x, side_y) / side_x + a.y - y1;
            meets = on_different_sides(from_off, to_off);
        } else {
            from_off = to_off = kNoCrossing;
            meets = on_different_sides(x0 - a.x, x1 - a.x);
        }
    }
};
Corner next_corner(const Area& a, int k) { return a.corners[k + 1 < a.corner_count ? k + 1 : 0]; }

// Turns a direction as the original does, with the sine and cosine kept to 64 bits.
struct Turned { double x, y; };
Turned turned(double x, double y, double angle) {
    return {x87::cosine_times(angle, x) - x87::sine_times(angle, y), x87::cosine_times(angle, y) + x87::sine_times(angle, x)};
}
bool outside_of_level(const Object& o) { return o.x < 0 && o.y < 0; }
} // namespace

int flat_distance(int x0, int y0, int x1, int y1) {
    const int a = std::abs(x1 - x0), b = std::abs(y1 - y0);
    return a + b - (std::min(a, b) >> 1);
}

bool is_at(const Object& o, Point p) {
    return p.z >= o.z && o.height + o.z >= p.z && uint32_t(flat_distance(int(o.x), int(o.y), p.x, p.y)) < o.radius;
}
Object* object_at(Point p) {
    for (int n = 0; n < kObjects; ++n) if (Object& o = object(n); o.used && is_at(o, p)) return &o;
    return nullptr;
}

bool touches(const Object& o, const Area& a) {
    if (a.top <= o.z || a.bottom >= o.height + o.z) return false;
    if (inside(a, int16_t(int(o.x)), int16_t(int(o.y)))) return true;
    for (int k = 0; k < a.corner_count; ++k) {
        const Corner p = a.corners[k], q = next_corner(a, k);
        // Across the side and along it, seen from its middle
        const Turned t = turned(o.x - half(p.x + q.x), o.y - half(p.y + q.y), a.angles[k] + kHalfPi);
        if (std::abs(int(t.x)) < a.lengths[k] / 2 && o.radius > t.y && t.y >= 0) return true;
        const double x = o.x - p.x, y = o.y - p.y;
        const int distance = int(-turned(x, y, x87::atan2_times(y, -x, 1)).x);   // to the corner
        if (distance < o.radius && distance >= 0) return true;
    }
    return false;
}

bool sees(Point from, int x, int y) {
    for (int n = 0; n < kAreas; ++n) {
        const Area& a = area(n);
        if (!a.used || !a.solid || a.only_some || !near_line(a, from.x, from.y, x, y) || a.bottom > from.z || a.top < from.z) continue;
        for (int k = 0; k < a.corner_count; ++k) if (Meeting(from.x, from.y, x, y, a.corners[k], next_corner(a, k)).meets) return false;
    }
    return true;
}

Object* target_ahead(Point from, int x, int y, std::optional<uint32_t> first_distance) {
    const double dx = x - from.x, dy = y - from.y;
    const double across = x87::atan2_plus(dx, dy, kPi) + kHalfPi;
    const int half_length = int(std::sqrt(dx * dx + dy * dy) * 0.5), middle_x = half(from.x + x), middle_y = half(from.y + y);
    const auto [left, right] = std::minmax(from.x, x);
    const auto [upper, lower] = std::minmax(from.y, y);
    Object* best = nullptr;
    uint32_t best_distance = 0;
    for (int n = 0; n < kObjects; ++n) {
        Object& o = object(n);
        if (!o.used || from.z < int(o.z) || o.height + int(o.z) < from.z || outside_of_level(o) || !o.magnet) continue;
        const double radius = o.radius;
        if (left > o.x + radius || right < o.x - radius || upper > o.y + radius || lower < o.y - radius) continue;
        const int off_x = int(o.x - middle_x), off_y = int(o.y - middle_y);
        const double sine = x87::sine_times(across, 1);                 // rounded here, unlike the cosine
        if (std::abs(int(x87::cosine_times(across, off_y) + off_x * sine)) >= o.radius) continue;
        if (std::abs(int(x87::cosine_times(across, off_x) - off_y * sine)) >= half_length + o.radius) continue;
        if (!sees(from, int(o.x), int(o.y))) continue;
        const uint32_t distance = uint32_t(flat_distance(from.x, from.y, int(o.x), int(o.y)));
        if (!best) { best = &o; best_distance = first_distance.value_or(distance); }
        else if (distance < best_distance) { best = &o; best_distance = distance; }
    }
    return best;
}

Object* target_in_cone(Point from, int x, int y, int degrees, int height) {
    constexpr int kAnyHeight = 10000, kClose = 150;
    const double ahead = x87::atan2_plus(x - from.x, y - from.y, kPi), ahead_again = ahead + kTwoPi;
    const uint32_t farthest = uint32_t(flat_distance(from.x, from.y, x, y));
    Object* best = nullptr;
    uint32_t best_distance = 0;
    int best_magnet = 1;
    for (int n = 0; n < kObjects; ++n) {
        Object& o = object(n);
        if (!o.used || outside_of_level(o)) continue;
        if (height < kAnyHeight && (o.z - height > from.z || o.height + o.z + height < from.z)) continue;
        const double direction = x87::atan2_plus(o.x - from.x, o.y - from.y, kPi);
        const uint32_t distance = uint32_t(flat_distance(from.x, from.y, int(o.x), int(o.y)));
        if (distance > farthest || !o.magnet) continue;
        const double wider = distance < kClose ? std::min(std::sqrt(double(kClose - distance)), 6.0) : 1.0;   // the closer, the easier
        const double tolerance = degrees * kPi * (1.0 / 360) * wider;
        if (std::abs(direction - ahead) > tolerance && std::abs(direction - ahead_again) > tolerance && std::abs(direction + kTwoPi - ahead) > tolerance) continue;
        if (!sees(from, int(o.x), int(o.y)) && !sees({from.x, from.y, int(o.z)}, int(o.x), int(o.y))) continue;
        if (!o.radius || !o.height) continue;
        if (best && o.magnet <= best_magnet && !(distance < best_distance && o.magnet >= best_magnet && best->object_class != 0)) continue;
        best = &o; best_distance = distance; best_magnet = o.magnet;
    }
    return best;
}

bool can_walk(Walker who, Point from, Point to) {
    struct Crossing { bool leaves; const Area* area; uint16_t x, y, order; };
    constexpr size_t kMost = 100;
    static std::vector<Crossing> crossings;
    crossings.clear();
    const uint16_t x0 = uint16_t(from.x), y0 = uint16_t(from.y), x1 = uint16_t(to.x), y1 = uint16_t(to.y);
    for (int n = 0; n < kAreas && crossings.size() < kMost; ++n) {
        const Area& a = area(n);
        if (!a.used || !a.solid || !near_line(a, x0, y0, x1, y1)) continue;
        if (inside(a, int16_t(x0), int16_t(y0))) {
            crossings.push_back({false, &a, x0, y0, 0});
            if (crossings.size() == kMost) break;
        }
        for (int k = 0; k < a.corner_count && crossings.size() < kMost; ++k) {
            const Corner p = a.corners[k], q = next_corner(a, k);
            const Meeting m(x0, y0, x1, y1, p, q);
            if (!m.meets) continue;
            Crossing c{false, &a, 0, 0, 0};
            const auto at = [&](int x, int y) { c.x = uint16_t(x); c.y = uint16_t(y); };
            if (!m.a_off) at(p.x, p.y);
            else if (!m.b_off) at(q.x, q.y);
            else if (!m.from_off) at(x0, y0);
            else if (!m.to_off) at(x1, y1);
            else if (!m.dx) at(x0, times(x0 - p.x, m.side_y) / m.side_x + p.y);
            else if (!m.side_x) at(p.x, times(p.x - x0, m.dy) / m.dx + y0);
            else {
                at(x0 - times(times(m.from_off, m.side_x), m.dx) / (times(m.side_y, m.dx) - times(m.dy, m.side_x)), 0);
                c.y = uint16_t(times(c.x - x0, m.dy) / m.dx + y0);
            }
            if (!m.dx) c.leaves = p.x < x0 || (p.x == x0 && q.x > x0) ? m.dy >= 0 : m.dy <= 0;
            else {
                const int turn = m.dx < 0 ? -1 : 1;
                c.leaves = m.a_off ? m.a_off * turn < 0 : m.b_off * turn >= 0;
            }
            const int along = std::abs(m.dy) > std::abs(m.dx) ? std::abs(c.y - y0) : std::abs(c.x - x0);
            c.order = uint16_t(along * 2 + c.leaves);
            crossings.push_back(c);
        }
    }
    sort_as_original(std::span(crossings), [](const Crossing& a, const Crossing& b) { return a.order - b.order; }, PivotMoves::Yes);

    static std::vector<const Area*> here;     // the areas that the walker is in
    here.clear();
    uint16_t z = uint16_t(from.z);
    for (size_t n = 0; n < crossings.size();) {
        const uint16_t x = crossings[n].x, y = crossings[n].y;
        for (; n < crossings.size() && crossings[n].x == x && crossings[n].y == y; ++n) {
            if (!crossings[n].leaves) here.push_back(crossings[n].area);
            else if (const auto it = std::ranges::find(here, crossings[n].area); it != here.end()) here.erase(it);
        }
        // The highest floor within reach with enough room above it; the bottom of the level only if nothing solid is there.
        const bool blocked = std::ranges::any_of(here, [&](const Area* a) { return a->top > 0 && a->bottom <= who.height; });
        int floor = blocked ? -1 : 0;
        for (const Area* a : here) {
            if (a->top < floor || a->top > z + who.climb) continue;
            if (std::ranges::none_of(here, [&](const Area* b) { return b != a && b->top > a->top && b->bottom <= a->top + who.height; })) floor = a->top;
        }
        if (floor == -1 || z - floor > who.drop) return false;
        z = uint16_t(floor);
    }
    const uint16_t goal = uint16_t(to.z);
    return z > goal - who.height && z <= goal;
}

namespace {
#pragma pack(push, 1)
struct WayPoint { uint16_t x, y, z, neighbour_count, neighbours[8]; };
struct Reached {                          // what the search knows about a way point; 16 bytes
    int32_t cost;                         // of the way there and, estimated, on to the goal
    uint16_t before, steps;               // the point before it; 0xffff: none
    uint16_t to_goal;                     // straight on
    uint32_t known;
    uint16_t place;                       // in the heap; 0: not there
};
#pragma pack(pop)
static_assert(sizeof(WayPoint) == 24 && sizeof(Reached) == 16);
const WayPoint& way_point(int n) { return ref<WayPoint>(0x47c8d8 + addr(n) * 24); }
Reached& reached(int n) { return ref<Reached>(0x4f21c0 + addr(n) * 16); }
uint32_t way_point_count() { return ref<uint32_t>(0x4e3c10); }

// The points still to be looked at, the cheapest first: a heap that begins at 1.
uint16_t& waiting() { return ref<uint16_t>(0x50e5a8); }
uint16_t& heap(uint32_t n) { return ref<uint16_t>(0x50e474 + n * 2); }
void put(uint32_t n, uint16_t point) { heap(n) = point; reached(point).place = uint16_t(n); }
void move_up(uint32_t n) {
    const uint16_t point = heap(n);
    for (; n > 1 && reached(heap(n / 2)).cost > reached(point).cost; n /= 2) put(n, heap(n / 2));
    put(n, point);
}
void move_down(uint32_t n) {
    const uint16_t point = heap(n);
    while (n <= waiting() / 2u) {
        uint32_t next = n * 2;
        if (next < waiting() && reached(heap(next + 1)).cost < reached(heap(next)).cost) ++next;
        if (reached(point).cost < reached(heap(next)).cost) break;
        put(n, heap(next));
        n = next;
    }
    put(n, point);
}
void add(int point) { heap(++waiting()) = uint16_t(point); move_up(waiting()); }
// The last one keeps the mark of being in the heap, and the search will not add it a second time. The original does the same.
int take_cheapest() {
    if (!waiting()) return -1;
    const uint16_t point = heap(1);
    reached(point).place = 0;
    heap(1) = heap(waiting()--);
    move_down(1);
    return point;
}
double distance(double x, double y, double z) { return std::sqrt(x * x + y * y + z * z); }
} // namespace

int find_path(const Object& o, Point to, std::span<Object::WayPoint> way) {
    const Walker who{o.height, uint16_t(climb_height()), kDrop};
    const Point here{int(o.x), int(o.y), int(o.z)}, goal{uint16_t(to.x), uint16_t(to.y), uint16_t(to.z)};
    const auto write = [&](size_t n, int x, int y, int z) { if (n < way.size()) way[n] = {uint16_t(x), uint16_t(y), uint16_t(z)}; };
    if (can_walk(who, here, goal)) { way[0] = {uint16_t(goal.x), uint16_t(goal.y), uint16_t(goal.z)}; return 1; }

    const int straight = int(distance(goal.x - o.x, goal.y - o.y, goal.z - o.z));
    waiting() = 0;
    struct Near { uint16_t point, distance; };
    std::vector<Near> nearest;            // the 8 way points around the object
    for (uint32_t n = 0; n < way_point_count(); ++n) {
        const WayPoint& p = way_point(int(n));
        reached(int(n)).known = 0;
        reached(int(n)).to_goal = uint16_t(int(distance(goal.x - p.x, goal.y - p.y, goal.z - p.z)));
        const Near found{uint16_t(n), uint16_t(int(distance(p.x - o.x, p.y - o.y, p.z - o.z)))};
        nearest.insert(std::ranges::upper_bound(nearest, found.distance, {}, &Near::distance), found);
        if (nearest.size() > 8) nearest.pop_back();
    }
    for (const Near& n : nearest) {
        const WayPoint& p = way_point(n.point);
        if (!can_walk(who, here, {p.x, p.y, here.z})) continue;         // at the height of the object
        Reached& r = reached(n.point);
        r.before = 0xffff; r.steps = 0; r.known = 1;
        r.cost = r.to_goal + n.distance - uint16_t(straight);
        add(n.point);
    }
    for (int n; (n = take_cheapest()) >= 0;) {
        const WayPoint& p = way_point(n);
        const Reached& r = reached(n);
        if (can_walk(who, {p.x, p.y, p.z}, goal)) {
            const size_t steps = r.steps;
            write(steps + 1, goal.x, goal.y, goal.z);
            for (int k = n;; k = reached(k).before) {
                write(reached(k).steps, way_point(k).x, way_point(k).y, way_point(k).z);
                if (!reached(k).steps) break;
            }
            return int(std::min(steps + 2, way.size()));
        }
        for (int k = 0; k < p.neighbour_count; ++k) {
            const uint16_t next = p.neighbours[k];
            if (next == r.before) continue;
            const WayPoint& q = way_point(next);
            Reached& s = reached(next);
            const int cost = int(distance(q.x - p.x, q.y - p.y, q.z - p.z) + r.cost + s.to_goal - r.to_goal);
            if (s.known && cost >= s.cost) continue;
            s.cost = cost; s.before = uint16_t(n); s.steps = uint16_t(r.steps + 1);
            if (s.known && s.place) move_up(s.place);
            else { s.known = 1; add(next); }
        }
    }
    return 0;
}

namespace {
int whole(uint32_t v) { return int32_t(v); }
Point point(uint32_t x, uint32_t y, uint32_t z) { return {whole(x), whole(y), whole(z)}; }
void leave(guest::Call& c, addr where, Object* found) {
    c.r.eax = found != nullptr;
    if (found) ref<addr>(where) = addr(reinterpret_cast<uintptr_t>(found));
}
// Points around an area, so that lines cross it in every way.
struct Situation {
    std::mt19937& bits;
    int from(int a, int b) { return a + int(bits() % uint32_t(b - a + 1)); }
    const Area* some_area() {
        for (int tries = 0; tries < 400; ++tries) if (const Area& a = area(from(0, kAreas - 1)); a.used && a.solid) return &a;
        return nullptr;
    }
    Point around(const Area& a) {
        if (from(0, 3) == 0 && a.corner_count) { const Corner c = a.corners[from(0, a.corner_count - 1)]; return {std::max<int>(c.x, 0), std::max<int>(c.y, 0), height()}; }
        return {std::max(0, from(a.x0 - 80, a.x1 + 80)), std::max(0, from(a.y0 - 80, a.y1 + 80)), height()};
    }
    int height() { return from(0, 1) ? 0 : from(0, 150); }
    void scatter_objects(const Area& a) {
        for (int n = 0; n < kObjects; ++n) if (Object& o = object(n); o.used) {
            const Point p = around(a);
            o.x = p.x + from(0, 7) / 8.0; o.y = p.y + from(0, 7) / 8.0; o.z = from(0, 1) ? 0 : from(0, 400) / 8.0;
            o.magnet = uint16_t(from(0, 3)); o.radius = uint16_t(from(0, 60)); o.height = uint16_t(from(0, 90));
        }
    }
};
void vary_line(std::mt19937& bits, guest::Call& c) {      // from eax, edx to ebx, ecx, at the height in the first argument
    Situation s{bits};
    if (const Area* a = s.some_area()) {
        const Point p = s.around(*a), q = s.around(*a);
        c.r.eax = uint32_t(p.x); c.r.edx = uint32_t(p.y); c.r.ebx = uint32_t(s.from(0, 5) ? q.x : p.x); c.r.ecx = uint32_t(s.from(0, 5) ? q.y : p.y); c.args[0] = uint32_t(p.z);
    }
}
void vary_targets(std::mt19937& bits, guest::Call& c) {
    Situation s{bits};
    if (const Area* a = s.some_area()) s.scatter_objects(*a);
    vary_line(bits, c);
}

// Goes with them: 0x40e104 0x41dec8
constexpr Function kFunctions[] = {
    {.where = 0x40e188, .name = "point within an object", .run = [](guest::Call& c) { c.r.eax = is_at(ref<Object>(c.r.eax), point(c.r.edx, c.r.ebx, c.r.ecx)); }, .prologue = 5,
     .vary = [](std::mt19937& bits, guest::Regs& r) {
         Object& o = object(int(bits() % kObjects));
         o.radius = uint16_t(bits() % 60); o.height = uint16_t(bits() % 60); o.x = 100 + bits() % 80 / 8.0; o.y = 100 + bits() % 80 / 8.0; o.z = bits() % 400 / 8.0;
         r.eax = addr(reinterpret_cast<uintptr_t>(&o)); r.edx = 50 + bits() % 100; r.ebx = 50 + bits() % 100; r.ecx = bits() % 100;
     }, .probe = [](guest::Call&, addr) {}},
    {.where = 0x40e37c, .name = "object at a point", .run = [](guest::Call& c) { leave(c, c.r.ecx, object_at(point(c.r.eax, c.r.edx, c.r.ebx))); }, .prologue = 6,
     .output = [](const guest::Call& c) { return Function::Output{c.r.ecx, 4}; },
     .vary_call = [](std::mt19937& bits, guest::Call& c) {
         Situation s{bits};
         if (const Area* a = s.some_area()) { s.scatter_objects(*a); const Point p = s.around(*a); c.r.eax = uint32_t(p.x); c.r.edx = uint32_t(p.y); c.r.ebx = uint32_t(p.z); }
     }, .probe = [](guest::Call& c, addr memory) { c.r.ecx = memory; }},
    {.where = 0x40dbf8, .name = "object touches an area", .run = [](guest::Call& c) { c.r.eax = touches(ref<Object>(c.r.eax), ref<Area>(c.r.edx)); }, .prologue = 5,
     .vary_call = [](std::mt19937& bits, guest::Call& c) {
         Situation s{bits};
         if (const Area* a = s.some_area()) {
             Object& o = ref<Object>(c.r.eax);
             const Point p = s.around(*a);
             o.x = p.x + s.from(0, 7) / 8.0; o.y = p.y + s.from(0, 7) / 8.0; o.z = a->bottom + s.from(-10, 40) / 2.0; o.radius = uint16_t(s.from(0, 60));
             c.r.edx = addr(reinterpret_cast<uintptr_t>(a));
         }
     }},
    {.where = 0x40ee88, .name = "line of sight", .run = [](guest::Call& c) { c.r.eax = sees(point(c.r.eax, c.r.edx, c.args[0]), whole(c.r.ebx), whole(c.r.ecx)); },
     .prologue = 6, .stack_arguments = 1, .callee_pops = true, .vary_call = vary_line},
    {.where = 0x40e3e4, .name = "target straight ahead", .run = [](guest::Call& c) { leave(c, c.args[1], target_ahead(point(c.r.eax, c.r.edx, c.args[0]), whole(c.r.ebx), whole(c.r.ecx))); },
     .prologue = 5, .stack_arguments = 2, .callee_pops = true, .output = [](const guest::Call& c) { return Function::Output{c.args[1], 4}; }, .vary_call = vary_targets,
     .by_chance = [](const guest::Call& c, uint32_t result) {
         if (!result) return false;
         const auto* const found = ptr<const Object>(ref<addr>(c.args[1]));
         const Point from = point(c.r.eax, c.r.edx, c.args[0]);
         const auto with = [&](uint32_t first) { return target_ahead(from, whole(c.r.ebx), whole(c.r.ecx), first) == found; };
         if (with(0) || with(~0u)) return true;
         for (int n = 0; n < kObjects; ++n)   // anything between two of the distances gives the same as one of these
             if (const Object& o = object(n); o.used && with(uint32_t(flat_distance(from.x, from.y, int(o.x), int(o.y))) + 1)) return true;
         return false;
     }},
    {.where = 0x40e77c, .name = "target in a cone", .run = [](guest::Call& c) {
         leave(c, c.args[3], target_in_cone(point(c.r.eax, c.r.edx, c.args[0]), whole(c.r.ebx), whole(c.r.ecx), whole(c.args[1]), whole(c.args[2])));
     }, .prologue = 5, .stack_arguments = 4, .callee_pops = true, .output = [](const guest::Call& c) { return Function::Output{c.args[3], 4}; },
     .vary_call = [](std::mt19937& bits, guest::Call& c) {
         vary_targets(bits, c);
         c.args[1] = bits() % 120; c.args[2] = bits() % 3 ? bits() % 100 : 10000;
     }},
    {.where = 0x40f1a8, .name = "walk straight on", .run = [](guest::Call& c) {
         c.r.eax = can_walk({uint16_t(c.r.eax), uint16_t(c.r.edx), uint16_t(c.r.ebx)}, point(c.r.ecx, c.args[0], c.args[1]), point(c.args[2], c.args[3], c.args[4]));
     }, .prologue = 6, .stack_arguments = 5, .callee_pops = true,
     .vary_call = [](std::mt19937& bits, guest::Call& c) {
         Situation s{bits};
         const Area *a = s.some_area(), *b = s.some_area();
         if (!a) return;
         const Point p = s.around(*a), q = s.around(s.from(0, 1) ? *a : *b);
         c.r.eax = uint32_t(s.from(1, 90)); c.r.edx = uint32_t(s.from(0, 60)); c.r.ebx = uint32_t(s.from(0, 250));
         c.r.ecx = uint32_t(p.x); c.args[0] = uint32_t(p.y); c.args[1] = uint32_t(p.z);
         c.args[2] = uint32_t(s.from(0, 5) ? q.x : p.x); c.args[3] = uint32_t(s.from(0, 5) ? q.y : p.y); c.args[4] = uint32_t(q.z);
     }},
    // Goes with them: 0x41b3a4 0x41b454 0x41b56c
    {.where = 0x41b5cc, .name = "find a path", .run = [](guest::Call& c) {
         const int n = find_path(ref<Object>(c.r.eax), point(c.r.edx, c.r.ebx, c.r.ecx), {ptr<Object::WayPoint>(c.args[2]), uint16_t(c.args[0])});
         c.r.eax = n != 0;
         if (n) ref<uint16_t>(c.args[1]) = uint16_t(n);
     }, .prologue = 5, .stack_arguments = 3, .callee_pops = true,
     .outputs = [](const guest::Call& c, std::vector<Function::Output>& to) { to.push_back({c.args[1], 2}); to.push_back({c.args[2], uint16_t(c.args[0]) * uint32_t(sizeof(Object::WayPoint))}); },
     .vary_call = [](std::mt19937& bits, guest::Call& c) {
         Situation s{bits};
         const Area *a = s.some_area(), *b = s.some_area();
         if (!a) return;
         Object& o = ref<Object>(c.r.eax);
         const Point p = s.around(*a), q = s.around(*b);
         o.x = p.x + s.from(0, 7) / 8.0; o.y = p.y + s.from(0, 7) / 8.0; o.z = p.z; o.height = uint16_t(s.from(1, 90));
         if (way_point_count() && s.from(0, 2)) { const WayPoint& w = way_point(s.from(0, int(way_point_count()) - 1)); c.r.edx = w.x; c.r.ebx = w.y; c.r.ecx = w.z; }
         else { c.r.edx = uint32_t(q.x); c.r.ebx = uint32_t(q.y); c.r.ecx = uint32_t(q.z); }
     }, .variations = 3000},
};
} // namespace

std::span<const Function> search() { return kFunctions; }
} // namespace ijh::port
