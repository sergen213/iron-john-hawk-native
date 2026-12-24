// One step of all objects. It is cut into pieces: everything moves up to the next collision, the objects concerned change
// their way, and so on until the step is used up.
#include "port/physics.h"
#include "port/collision.h"
#include "port/port.h"
#include <algorithm>
#include <cmath>

namespace ijh::port {
namespace {
constexpr int kObjects = 256, kAreas = 200;
constexpr double kNever = 100, kUnknown = 2; // times of events that do not happen; the original has two

bool solid(const Object& o) { return o.used && o.radius && o.height; }
bool on_map(const Object& o) { return o.x >= 0 || o.y >= 0; }

// Looks for the first contact of an object with the objects from `from` to `to` and with all areas.
Contact find_contact(int n, int from, int to, bool only_on_map) {
    Object& o = object(n);
    Contact found{};
    found.time = 1 - step_elapsed();
    for (int k = from; k < to; ++k) {
        if (!solid(object(k)) || k == n || (only_on_map && !on_map(object(k)))) continue;
        touch_object(o, object(k), found);
        if (found.time == 0) break;
    }
    for (int k = 0; k < kAreas; ++k) {
        if (!area(k).used || (area(k).only_some && !o.meets_some)) continue;
        touch_area(area(k), o, found);
        if (found.time == 0) break;
    }
    return found;
}
void note(Event& e, const Contact& found) {
    const auto copy = [](const Response& r, double (&velocity)[3], double (&step)[3]) { std::ranges::copy(r.velocity, velocity); std::ranges::copy(r.step, step); };
    switch (found.kind) {
    case Contact::WithObject:
        e.kind = Event::WithObject; e.time = found.time;
        e.other = int16_t(found.second.get() - &object(0));
        copy(found.first_response, e.velocity, e.step);
        copy(found.second_response, e.other_velocity, e.other_step);
        break;
    case Contact::WithArea:
        e.kind = Event::WithArea; e.time = found.time;
        e.area = int16_t(found.area.get() - &area(0));
        copy(found.response, e.velocity, e.step);
        e.on_top = found.response.on_top;
        break;
    case Contact::None: e.kind = Event::None; e.time = kNever; break;
    }
}
// After an object has changed its way.
void look_again(Event& e, const Object& o) {
    const int n = int(&o - &object(0));
    e.kind = Event::None; e.time = kUnknown;
    if (solid(object(n))) note(e, find_contact(n, 0, kObjects, false));
}

void meet_area(Event& e, Object& o) {
    ++o.contacts;
    (e.on_top ? o.floor : o.wall) = e.area;
    if (o.contacts <= kMostContacts) {
        std::ranges::copy(e.step, o.step); std::ranges::copy(e.velocity, o.velocity);
    } else {
        o.step[0] = o.step[1] = 0; o.step[2] = e.step[2];
        o.velocity[0] = o.velocity[1] = 0; o.velocity[2] = e.velocity[2];
        o.still = 1;
    }
    if (o.contacts <= kMostContacts + 1) look_again(e, o);
    else { e.kind = Event::None; e.time = kUnknown; }
}
void meet_object(Event& e, Object& o) {
    const int n = int(&o - &object(0)), other = e.other;
    Object& p = object(other);
    ++o.contacts; ++p.contacts;
    o.touched = int16_t(other); p.touched = int16_t(n);
    // Up and down both go on as before.
    const auto turn_away = [](Object& it, Event& its, const double* step, const double* velocity) {
        const bool goes_on = it.contacts <= kMostContacts;
        for (int k = 0; k < 2; ++k) { it.step[k] = goes_on ? step[k] : 0; it.velocity[k] = goes_on ? velocity[k] : 0; }
        if (!goes_on) it.still = 1;
        if (it.contacts <= kMostContacts + 1) look_again(its, it);
        else { its.kind = Event::None; its.time = kNever; }
    };
    turn_away(o, e, e.step, e.velocity);
    // As in the original: the second object's way is read after the first has looked again, which may have changed it.
    turn_away(p, event(other), e.other_step, e.other_velocity);
}

void begin_step(Object& o) {
    o.still = 0; o.contacts = 0;
    const bool stands = o.floor != -1 && area(o.floor).top == o.z && o.velocity[2] == 0 && inside(area(o.floor), int16_t(int(o.x)), int16_t(int(o.y)));
    if (!stands) { o.velocity[2] -= gravity(); o.floor = -1; }
    o.wall = o.touched = o.unknown_68 = -1;
    const Frame& f = object_class(o.object_class).animations.get()[o.animation].frames[o.direction].get()[int(o.frame)];
    for (int k = 0; k < 3; ++k) o.step[k] = o.velocity[k] + f.move[k];
    if (o.z + o.step[2] < 0) o.step[2] = -o.z;
    if (o.floor != -1 && !o.velocity[0] && !o.velocity[1] && !f.move[0] && !f.move[1]) o.still = 1;
}
void move(Object& o, double time) { o.x += o.step[0] * time; o.y += o.step[1] * time; o.z += o.step[2] * time; }

} // namespace

void step_objects() {
    int count = 0;                        // up to the last one that takes part
    for (int n = 0; n < kObjects; ++n) if (solid(object(n)) && on_map(object(n))) { begin_step(object(n)); count = n + 1; }
    step_elapsed() = 0;
    for (int n = 0; n < count; ++n) if (solid(object(n)) && on_map(object(n))) note(event(n), find_contact(n, n + 1, count, true));

    for (;;) {
        double time = 1 - step_elapsed();
        int next = -1;
        for (int n = 0; n < count; ++n)
            if (solid(object(n)) && event(n).kind != Event::None && event(n).time < time) { time = event(n).time; next = n; }
        if (next < 0) break;
        if (time > 0)
            for (int n = 0; n < count; ++n) if (solid(object(n))) {
                move(object(n), time);
                if (event(n).kind != Event::None) event(n).time -= time;
            }
        step_elapsed() += time;
        if (event(next).kind == Event::WithArea) meet_area(event(next), object(next));
        else meet_object(event(next), object(next));
    }
    for (int n = 0; n < count; ++n) if (solid(object(n))) move(object(n), 1 - step_elapsed());
    for (int n = 0; n < count; ++n) {     // what is within a pixel of its floor stands on it
        Object& o = object(n);
        if (!o.used || o.floor == -1) continue;
        const double top = area(o.floor).top;
        if (const int z = int(o.z); z >= top - 1 && z <= top + 1) { o.velocity[2] = 0; o.z = top; }
    }
}

namespace {
// Objects crowded together, falling and running at each other and at the walls around them.
void vary(std::mt19937& random, guest::Regs&) {
    const auto in = [&](int from, int to) { return int(random() % uint32_t(to - from + 1)) + from; };
    Object* first = nullptr;
    for (int n = 0; n < kObjects; ++n) {
        Object& o = object(n);
        if (!solid(o)) continue;
        if (!first) first = &o;
        else if (in(0, 2)) { o.x = first->x + in(-9000, 9000) / 100.0; o.y = first->y + in(-9000, 9000) / 100.0; o.z = first->z + (in(0, 1) ? 0 : in(-20, 60)); }
        for (double& v : o.velocity) v = in(0, 2) ? in(-3000, 3000) / 100.0 : 0;
        if (in(0, 1)) o.velocity[2] = 0;
        if (!in(0, 3)) o.z += in(-3, 3);
    }
}

Event& event_at(uint32_t a) { return ref<Event>(a); }
constexpr Function kFunctions[] = {
    {.where = 0x4163d8, .name = "meet an area", .run = [](guest::Call& c) { meet_area(event_at(c.r.eax), ref<Object>(c.r.edx)); }, .prologue = 6, .result = 0},
    {.where = 0x416ab0, .name = "meet an object", .run = [](guest::Call& c) { meet_object(event_at(c.r.eax), ref<Object>(c.r.edx)); }, .prologue = 7, .result = 0},
    {.where = 0x416cc4, .name = "look for the next contact", .run = [](guest::Call& c) { look_again(event_at(c.r.eax), ref<Object>(c.r.edx)); }, .prologue = 5, .result = 0},
    {.where = 0x417014, .name = "step of all objects", .run = [](guest::Call&) { step_objects(); }, .prologue = 6, .result = 0, .vary = vary, .variations = 1000},
};
} // namespace

std::span<const Function> physics() { return kFunctions; }
} // namespace ijh::port
