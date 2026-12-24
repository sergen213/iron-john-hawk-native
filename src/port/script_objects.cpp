// Operations of the scripts for objects: finding them, geometry between them, movement and paths.
#include "port/collision.h"
#include "port/script.h"
#include "port/script_engine.h"
#include "port/script_math.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace ijh::port::script {
namespace {
constexpr int kObjects = 256;
uint32_t address(const Object& o) { return guest::to_guest(&o); }
struct Place { int x, y, z; };
Place place(const Object& o) { return {int(o.x), int(o.y), int(o.z)}; }
int16_t shifted(int from, int by) { return int16_t(from + by); }          // coordinates of scripts have 16 bits

// ---- between two places --------------------------------------------------------------------------------------
int distance_of(const Object& a, const Object& b) { return distance(int(a.x), int(a.y), int(b.x), int(b.y)); }
int direction_to(const Object& a, const Object& b) { return direction(int(b.x - a.x), int(b.y - a.y)); }
int angle_to(const Object& a, const Object& b) { return angle(int16_t(int(b.x - a.x)), int16_t(int(b.y - a.y))); }
template <auto F> void with_target(Step& s) { s.set(1, F(s.self, *s.self.target)); }
template <auto F> void with_object(Step& s) { s.set(1, F(s.self, object(s.value(2)))); }
void line_distance(Step& s) { s.set(1, distance(s.value(2), s.value(3), s.value(4), s.value(5))); }
void line_direction(Step& s) { s.set(1, direction(s.value(4) - s.value(2), s.value(5) - s.value(3))); }
void line_angle(Step& s) { s.set(1, angle(int16_t(s.value(4) - s.value(2)), int16_t(s.value(5) - s.value(3)))); }

// Where one gets from (0, 0) in a direction.
void put_point(const Step& s, double angle, int far) {
    const int x = int(x87::sine_times(angle, far)), y = int(x87::cosine_times(angle, -far));
    s.set(1, x); s.set(2, y);
}
double radians(double degrees) { return degrees * 3.14159 * 0.005555555555555555; }
void point_at(Step& s) { put_point(s, radians(s.full_value(3)), s.value(4)); }
void flat_point_at(Step& s) { put_point(s, flattened(radians(s.value(3))), s.value(4)); }

// The area where an object is, by its outline or its body.
void is_in_area(Step& s) {
    const int o = s.value(2);
    s.set(1, int(engine::call(0x40dbf8, {.eax = address(object(o)), .edx = guest::to_guest(&area(s.value(3)))})));
}
uint32_t sees(Place from, int x, int y, int z) { return engine::call(0x40ee88, {.eax = uint32_t(from.x), .ecx = uint32_t(y), .edx = uint32_t(from.y), .ebx = uint32_t(x)}, {uint32_t(z)}); }
Place middle_of(const Object& o) { return {int(o.x), int(o.y), int(o.z + o.height / 2)}; }
void sees_object(Step& s) {
    const Place from = middle_of(object(s.value(2))), to = place(object(s.value(3)));
    s.set(1, int(sees(from, to.x, to.y, from.z)));
}
void sees_place(Step& s) {                // the height that is given does not count, as in the original
    const Place from = middle_of(object(s.value(2)));
    s.set(1, int(sees(from, s.value(3), s.value(4), from.z)));
}

// ---- the target -------------------------------------------------------------------------------------------------
Object* used_object(int n) { return object(n).used ? &object(n) : nullptr; }
Object* object_at_place(int16_t x, int16_t y, int16_t z) {
    const engine::Shared<addr> found;
    return engine::call(0x40e37c, {.eax = uint32_t(int32_t(x)), .ecx = found.at(), .edx = uint32_t(int32_t(y)), .ebx = uint32_t(int32_t(z))}) ? ptr<Object>(*found) : nullptr;
}
// The search passes over the one who looks, by hiding it for so long.
template <class Search> Object* apart_from(Object& self, Search search) {
    const engine::Shared<addr> found;
    self.used = 0;
    const bool good = search(found.at());
    self.used = 1;
    return good ? ptr<Object>(*found) : nullptr;
}
Object* first_on_line(Object& self, int16_t x, int16_t y, int16_t z) {
    return apart_from(self, [&](addr found) {
        return engine::call(0x40e3e4, {.eax = uint32_t(int(self.x)), .ecx = uint32_t(int32_t(y)), .edx = uint32_t(int(self.y)), .ebx = uint32_t(int32_t(x))}, {uint32_t(int32_t(z)), found});
    });
}
constexpr int kAnyHeight = 0x4000;
Object* aimed_at(Object& self, int16_t x, int16_t y, int16_t z, int angle, int height) {
    return apart_from(self, [&](addr found) {
        return engine::call(0x40e77c, {.eax = uint32_t(int(self.x)), .ecx = uint32_t(int32_t(y)), .edx = uint32_t(int(self.y)), .ebx = uint32_t(int32_t(x))},
                            {uint32_t(int32_t(z)), uint32_t(angle), uint32_t(height), found});
    });
}
Object* first_near(const Object& self, int radius, int height) {
    for (int n = 0; n < kObjects; ++n) {
        Object& o = object(n);
        if (&o != &self && o.used && !(o.z < self.z) && height + self.z > o.z && uint32_t(distance_of(self, o)) <= uint32_t(radius)) return &o;
    }
    return nullptr;
}
Object* first_at_wall(const Object& self, int wall) {
    for (int n = 0; n < kObjects; ++n) if (&object(n) != &self && object(n).used && object(n).wall == wall) return &object(n);
    return nullptr;
}
void set_target(Object& self, const Object* o) { self.target.value = guest::to_guest(o); }
void target_by_number(Step& s) { set_target(s.self, used_object(s.value(1))); }
void target_beside(Step& s) {
    const Place p = place(s.self);
    const int16_t x = shifted(p.x, s.value(1)), y = shifted(p.y, s.value(2)), z = shifted(p.z, s.value(3));
    set_target(s.self, object_at_place(x, y, z));
}
void find_target(Step& s) {
    enum { Number, At, Beside, OnLineTo, OnLineBy, Near, AtWall, Aimed, OnLineAttractive, AimedHeight };
    Object& self = s.self;
    const Place p = place(self);
    const auto by_x = [&] { return shifted(p.x, s.value(3)); };
    const auto by_y = [&] { return shifted(p.y, s.value(4)); };
    const auto by_z = [&] { return shifted(p.z, s.value(5)); };
    const auto number = [&](int n) { return int16_t(s.value(n)); };
    Object* found = nullptr;
    switch (uint8_t(s.value(2))) {
    case Number: found = used_object(s.value(3)); break;
    case At: found = object_at_place(number(3), number(4), number(5)); break;
    case Beside: found = object_at_place(by_x(), by_y(), by_z()); break;
    case OnLineTo: found = first_on_line(self, number(3), number(4), number(5)); break;
    case OnLineBy: found = first_on_line(self, by_x(), by_y(), by_z()); break;
    case Near: found = first_near(self, s.value(3), s.value(4)); break;
    case AtWall: found = first_at_wall(self, s.value(3)); break;
    case Aimed: found = aimed_at(self, by_x(), by_y(), by_z(), s.value(6), kAnyHeight); break;
    case OnLineAttractive: found = first_on_line(self, by_x(), by_y(), by_z()); if (found && !found->magnet) found = nullptr; break;
    case AimedHeight: found = aimed_at(self, by_x(), by_y(), by_z(), s.value(6), s.value(7)); break;
    default: return;
    }
    set_target(self, found);
}

// Tells all objects whose bodies reach into a circle of the given radius, which is also a height.
void tell_around(const Object& center, Object& self, const int16_t* words) {
    uint16_t slot = 0;
    const Step s{self, global_module(), words, slot};
    const int radius = s.value(2), event = s.value(3);
    engine::Shared<Parameters> p;
    p->count = uint16_t(s.word(1) - 2);
    for (int n = 0; n < p->count; ++n) p->values[n] = int16_t(s.value(4 + n));
    for (int n = 0; n < kObjects; ++n) {
        Object& o = object(n);
        if (!o.used || radius + center.z < o.z || o.height + o.z < center.z) continue;
        if (uint32_t(distance_of(o, center)) <= uint32_t(radius + o.radius)) tell(o, event, *p);
    }
}
void event_around(Step& s) { tell_around(s.self, s.self, s.words); }
void event_around_target(Step& s) { if (s.self.target) tell_around(*s.self.target, s.self, s.words); }

// ---- movement ----------------------------------------------------------------------------------------------------------
struct Velocity { double x, y; };
double turned(double degrees) { return (degrees * 0.01745327777777778 + 1.570795) * -1.0 + 6.28318; }
Velocity toward(double turned_angle, int speed) { return {x87::cosine_times(turned_angle, -speed), x87::sine_times(turned_angle, speed)}; }
Velocity toward_signed(double turned_angle, double speed) { return {x87::cosine_times(turned_angle, -speed), x87::sine_times(turned_angle, speed)}; }  // -0 stays
Velocity straight(int degrees, int speed) { return toward(turned(degrees), speed); }
double flat_degrees(int degrees) { return flattened(radians(degrees)) * 180.0 * 0.3183101550488765; }
Velocity flat(int degrees, int speed) { return toward_signed((flattened(radians(degrees)) + 1.570795) * -1.0 + 6.28318, speed); }
Velocity flat_added(int degrees, int speed) { return toward(turned(flat_degrees(degrees)), speed); }
Velocity flat_whole(int degrees, int speed) { return straight(int16_t(int(flat_degrees(degrees))), speed); }        // cut to whole degrees
template <auto F, bool Adds, bool OfTarget> void set_velocity(Step& s) {
    const int degrees = s.value(1), speed = s.value(2);
    const Velocity v = F(degrees, speed);
    double (&to)[3] = (OfTarget ? *s.self.target : s.self).velocity;
    to[0] = Adds ? v.x + to[0] : v.x;
    to[1] = Adds ? v.y + to[1] : v.y;
}
template <bool OfTarget> void get_velocity(Step& s) {
    const Object& o = OfTarget ? *s.self.target : s.self;
    const double x = o.velocity[0], y = o.velocity[1];
    const double a = x87::atan2_times(x, -y, 1.0);
    const int degrees = (int16_t(int(x87::atan2_times(x, -y, 180.0) * 0.3183101550488765)) + 360) % 360;
    int speed = 0;
    if (std::abs(y) < std::abs(x)) speed = int(x87::by_sine(x, a) + 0.5);
    else if (y != 0) speed = int(x87::by_cosine(-y, a) + 0.5);
    s.set(1, degrees); s.set(2, speed);
}
void limit_speed(Step& s) {
    Object& o = s.self;
    const double limit = s.value(1), speed = std::sqrt(o.velocity[0] * o.velocity[0] + o.velocity[1] * o.velocity[1]);
    if (speed <= limit) return;
    const double factor = limit / speed;
    o.velocity[0] *= factor; o.velocity[1] *= factor;
}
void limit_speed_against(Step& s) {       // relative to a velocity
    Object& o = s.self;
    const int degrees = s.value(1);
    const Velocity v = straight(degrees, s.value(2));
    const double x = o.velocity[0] - v.x, y = o.velocity[1] - v.y;
    const double limit = s.value(3), speed = std::sqrt(x * x + y * y);
    if (speed <= limit) return;
    const double factor = limit / speed;
    o.velocity[0] = x * factor + v.x; o.velocity[1] = factor * y + v.y;
}
void copy_velocity(Step& s) { const Object& from = object(s.value(1)); std::ranges::copy(from.velocity, object(s.value(2)).velocity); }
void add_velocity(Step& s) {
    const Object& from = object(s.value(1));
    Object& to = object(s.value(2));
    for (int n = 0; n < 3; ++n) to.velocity[n] += from.velocity[n];
}

// ---- the list of objects -------------------------------------------------------------------------------------------------
void create_object(Object& self, const int16_t* words) {
    const uint16_t type = uint16_t(value_of(self, words[3]));
    int n = 0;
    while (n < kObjects && object(n).used) ++n;
    if (n == kObjects) { assign(self, words[1], 0); return; }
    engine::call(0x4113a8, {.eax = address(object(n)), .edx = type, .ebx = 0});
    assign(self, words[1], 1); assign(self, words[2], int16_t(n));
}
void create(Step& s) { create_object(s.self, s.words); }
void remove(Step& s) { object(s.value(1)).removed = 1; }
void put_found(Step& s, int n) {          // -1: none
    s.set(1, n >= 0);
    if (n >= 0) s.set(2, n);
}
void put_next(Step& s, int n) {
    while (n < kObjects && !object(n).used) ++n;
    put_found(s, n < kObjects ? n : -1);
}
void put_previous(Step& s, int n) {       // before n
    do --n; while (n >= 0 && !object(n).used);
    put_found(s, n);
}
void first_object(Step& s) { put_next(s, 0); }
void last_object(Step& s) { put_previous(s, kObjects); }
void next_object(Step& s) { put_next(s, int16_t(s.value(3) + 1)); }
void previous_object(Step& s) { put_previous(s, s.value(3)); }

// ---- paths -------------------------------------------------------------------------------------------------------------------
constexpr int kPathLength = 16, kReach = 200;
void find_path(Object& self, const int16_t* words) {
    enum { ToTarget = 152, ToObject, ToPlace };
    Object::WayPoint to{};
    const auto at = [](const Object& o) { return Object::WayPoint{uint16_t(int(o.x)), uint16_t(int(o.y)), uint16_t(int(o.z))}; };
    switch (words[0]) {
    case ToTarget: to = at(*self.target); break;
    case ToObject: to = at(object(uint16_t(value_of(self, words[2])))); break;
    case ToPlace: to = {uint16_t(value_of(self, words[2])), uint16_t(value_of(self, words[3])), uint16_t(value_of(self, words[4]))}; break;
    default: break;
    }
    const uint32_t found = engine::call(0x41b5cc, {.eax = address(self), .ecx = to.z, .edx = to.x, .ebx = to.y},
                                        {kPathLength, guest::to_guest(&self.path_length), guest::to_guest(self.path)});
    assign(self, words[1], int16_t(found));
}
void path(Step& s) { find_path(s.self, s.words); }
void forget_path(Step& s) { s.self.path_length = 0; }
void path_point(Step& s) {
    const Object::WayPoint& p = s.self.path[s.value(4)];
    s.set(1, p.x); s.set(2, p.y); s.set(3, p.z);
}
void can_walk(Step& s) {
    const Object& o = s.self;
    const uint32_t x = uint16_t(s.value(2)), y = uint16_t(s.value(3)), z = uint16_t(s.value(4));
    s.set(1, int(engine::call(0x40f1a8, {.eax = o.height, .ecx = uint16_t(int(o.x)), .edx = uint16_t(climb_height()), .ebx = kReach},
                              {uint16_t(int(o.y)), uint16_t(int(o.z)), x, y, z})));
}

// ---- moving the view to a place and back -----------------------------------------------------------------------------------
struct Pan { int x, y, from_x, from_y, to_x, to_y, speed; };
Pan pan_of(const Step& s) { return {s.full_value(2), s.full_value(3), s.full_value(4), s.full_value(5), s.full_value(6), s.full_value(7), s.full_value(8)}; }
int length(int x, int y) { return int(std::sqrt(double(x * x + y * y))); }
void put_pan(Step& s, bool there, int x, int y) { s.set(1, there); s.set(2, x); s.set(3, y); }
void steady_pan(Step& s) {
    const Pan p = pan_of(s);
    if (p.speed > length(p.x - p.to_x, p.y - p.to_y)) { put_pan(s, true, p.to_x, p.to_y); return; }
    const int way = length(p.from_x - p.to_x, p.from_y - p.to_y);
    const int x = between(int16_t(p.x + (p.to_x - p.from_x) * p.speed / way), int16_t(p.from_x), int16_t(p.to_x));
    const int y = between(int16_t(p.y + (p.to_y - p.from_y) * p.speed / way), int16_t(p.from_y), int16_t(p.to_y));
    put_pan(s, x == p.to_x && y == p.to_y, x, y);
}
void slowing_pan(Step& s) {               // a share of what is left, but at least a pixel
    const Pan p = pan_of(s);
    int x = p.x, y = p.y;
    if (length(p.y - p.to_y, p.x - p.to_x) >= 4) {
        const auto approach = [&](int& at, int to) { if (at != to) at += (at < to ? 1 : -1) * std::max(std::abs((to - at) * p.speed / 100), 1); };
        approach(x, p.to_x); approach(y, p.to_y);
    }
    x = between(int16_t(x), int16_t(p.from_x), int16_t(p.to_x));
    y = between(int16_t(y), int16_t(p.from_y), int16_t(p.to_y));
    put_pan(s, x == p.to_x && y == p.to_y, x, y);
}

constexpr Entry kEntries[] = {
    {29, is_in_area}, {30, with_target<distance_of>}, {31, with_object<distance_of>}, {32, line_distance},
    {33, with_target<direction_to>}, {34, with_object<direction_to>}, {35, line_direction},
    {36, with_target<angle_to>}, {37, with_object<angle_to>}, {38, line_angle}, {39, point_at}, {40, flat_point_at},
    {41, target_by_number}, {42, target_beside}, {43, find_target}, {44, event_around}, {45, event_around_target},
    {46, get_velocity<false>}, {47, set_velocity<straight, false, false>}, {48, set_velocity<straight, true, false>},
    {49, set_velocity<flat, false, false>}, {50, set_velocity<flat_added, true, false>},
    {51, get_velocity<true>}, {52, set_velocity<straight, false, true>}, {53, set_velocity<flat_whole, false, true>},
    {54, set_velocity<straight, true, true>}, {55, set_velocity<flat_whole, true, true>},
    {56, limit_speed}, {57, limit_speed_against}, {58, copy_velocity}, {59, add_velocity},
    {70, create}, {71, remove}, {72, first_object}, {73, last_object}, {74, next_object}, {75, previous_object}, {76, sees_object}, {77, sees_place},
    {152, path}, {153, path}, {154, path}, {155, forget_path}, {156, path_point}, {157, can_walk}, {177, steady_pan}, {178, slowing_pan},
};

Object& self_of(const guest::Call& c) { return ref<Object>(c.r.eax); }
const int16_t* words_of(const guest::Call& c) { return ptr<const int16_t>(c.r.edx); }
void on_point(guest::Call& c) { uint16_t slot = 0; Step s{self_of(c), global_module(), words_of(c), slot}; point_at(s); }
void on_create(guest::Call& c) { create_object(self_of(c), words_of(c)); }
void on_tell_around(guest::Call& c) { tell_around(self_of(c), ref<Object>(c.r.edx), ptr<const int16_t>(c.r.ebx)); }
void on_path(guest::Call& c) { find_path(self_of(c), words_of(c)); }
constexpr Function kFunctions[] = {
    {.where = 0x41cb44, .name = "point in a direction", .run = on_point, .prologue = 6, .result = 0},
    {.where = 0x41cbf4, .name = "create an object", .run = on_create, .prologue = 5, .result = 0, .prove = rehearsal::proof<0x41cbf4, on_create, 0>},
    {.where = 0x41d81c, .name = "tell the objects around", .run = on_tell_around, .prologue = 6, .result = 0, .prove = rehearsal::proof<0x41d81c, on_tell_around, 0>},
    {.where = 0x41db64, .name = "look for a path", .run = on_path, .prologue = 5, .result = 0, .prove = rehearsal::proof<0x41db64, on_path, 0>},
};
} // namespace
std::span<const Entry> object_operations() { return kEntries; }
std::span<const Function> object_functions() { return kFunctions; }
} // namespace ijh::port::script
