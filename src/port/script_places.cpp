// Operations of the scripts for places: areas, lights, the map and what the view follows.
#include "port/collision.h"
#include "port/script.h"
#include "port/script_engine.h"
#include "port/script_math.h"
#include <cstring>

namespace ijh::port::script {
namespace {
constexpr int kAreas = 200, kLightAreas = 50, kFollowed = 4;
Area& light_area(int n) { return ref<Area>(0x469570 + addr(n) * addr(sizeof(Area))); }
uint8_t (&color_of(Area& light))[3] { return *reinterpret_cast<uint8_t (*)[3]>(light.mask); }     // light areas have no mask
PointLight& point_light(int n) { return ref<PointLight>(0x47c6f8 + addr(n) * addr(sizeof(PointLight))); }

// ---- areas -----------------------------------------------------------------------------------------------------
struct Point { uint16_t x, y; };
constexpr addr kAreaCorners = 0x50e7ac, kLightCorners = 0x50e7d4;            // where the corners of a new area are gathered

void create_area(Object& self, const int16_t* words) {                        // found, number, bottom, height, corners
    enum { Absolute = 117, Relative };
    const bool relative = words[0] == Relative;
    const int count = uint8_t((words[1] - 4) / 2);
    Point* const corners = ptr<Point>(kAreaCorners);
    for (int n = 0; n < count; ++n) {
        corners[n] = relative ? Point{uint16_t(int(self.x)), uint16_t(int(self.y))} : Point{};
        corners[n].x = uint16_t(corners[n].x + value_of(self, words[6 + 2 * n]));
        corners[n].y = uint16_t(corners[n].y + value_of(self, words[7 + 2 * n]));
    }
    const int bottom = int(relative ? self.z : 0) + value_of(self, words[4]), top = bottom + value_of(self, words[5]);
    const engine::Shared<uint16_t> number;
    const uint32_t good = engine::call(0x41261c, {.eax = uint16_t(bottom), .ecx = kAreaCorners, .edx = uint32_t(top), .ebx = uint32_t(count)}, {number.at()});
    assign(self, words[2], int16_t(good));
    if (good) assign(self, words[3], int16_t(*number));
}
void create(Step& s) { create_area(s.self, s.words); }
void create_copy(Step& s) {
    const engine::Shared<uint16_t> number;
    const uint32_t good = engine::call(0x41294c, {.eax = guest::to_guest(&area(s.value(3))), .edx = number.at()});
    s.set(1, int(good));
    if (good) s.set(2, *number);
}
void remove(Step& s) { engine::call(0x412990, {.eax = uint16_t(s.value(1))}); }
void copy(Step& s) {
    const int to = s.value(1);
    engine::call(0x412880, {.eax = guest::to_guest(&area(to)), .edx = guest::to_guest(&area(s.value(2)))});
}
void enable(Step& s) {
    const int n = s.value(1);
    if (n < 0 || n >= kAreas || !area(n).used) engine::give_up("a script enables an area that does not exist");
    area(n).solid = uint32_t(s.full_value(2));
}
void move_area(Area& a, int x, int y, int z) {
    a.x0 = int16_t(a.x0 + x); a.x1 = int16_t(a.x1 + x);
    a.y0 = int16_t(a.y0 + y); a.y1 = int16_t(a.y1 + y);
    a.bottom = int16_t(a.bottom + z); a.top = int16_t(a.top + z);
    for (int n = 0; n < a.corner_count; ++n) a.corners[n] = {int16_t(a.corners[n].x + x), int16_t(a.corners[n].y + y)};
}
template <auto Of> void move(Step& s) {
    Area& a = Of(s.value(1));
    const int x = s.value(2), y = s.value(3);
    move_area(a, x, y, s.value(4));
}
void rotate(Step& s) {
    Area& a = area(s.value(1));
    const int x = s.value(2), y = s.value(3);
    const double angle = s.value(4) * 3.14159 * 0.005555555555555555;
    uint32_t halves[2];
    std::memcpy(halves, &angle, sizeof angle);
    engine::call(0x412a94, {.eax = guest::to_guest(&a), .edx = uint32_t(x), .ebx = uint32_t(y)}, {halves[0], halves[1]});
}
template <auto Member> void get(Step& s) { s.set(1, int(area(s.value(2)).*Member)); }
void at_point(Step& s) {
    const int16_t x = int16_t(s.value(2)), y = int16_t(s.value(3));
    int n = 0;
    while (n < kAreas && !(area(n).used && inside(area(n), x, y))) ++n;
    s.set(1, n < kAreas ? n : -1);
}
void is_point_inside(Step& s) {
    const int x = s.value(2), y = s.value(3), z = s.value(4);
    const Area& a = area(s.value(5));
    s.set(1, z >= a.bottom && z <= a.top && inside(a, int16_t(x), int16_t(y)));
}
template <auto Of, int Count> void number_of_id(Step& s) {
    const int id = s.value(2);
    int n = 0;
    while (n < Count && !(Of(n).used && Of(n).id == id)) ++n;
    s.set(1, n < Count ? n : -1);
}
Area& any_area(int n) { return area(n); }
void put_found(Step& s, int n) {          // -1: none
    s.set(1, n >= 0);
    if (n >= 0) s.set(2, n);
}
void put_next(Step& s, uint16_t from) {
    int n = from;
    while (n < kAreas && !area(n).used) ++n;
    put_found(s, n < kAreas ? n : -1);
}
void put_previous(Step& s, int n) {       // before n
    do --n; while (n >= 0 && !area(n).used);
    put_found(s, n);
}
void first(Step& s) { put_next(s, 0); }
void next(Step& s) { put_next(s, uint16_t(s.value(3) + 1)); }
void last(Step& s) { put_previous(s, kAreas); }
void previous(Step& s) { put_previous(s, s.value(3)); }
template <bool OfTarget> void set_mask(Step& s) {             // only this area may hide the object; -1: all
    Object& o = OfTarget ? *s.self.target : s.self;
    const int n = s.value(1);
    o.has_mask = n != -1;
    if (o.has_mask) o.mask_area = uint16_t(n);
}
void set_shadow(Step& s) {
    const int n = s.value(1);
    s.self.has_shadow_area = n != -1;
    if (n != -1) s.self.shadow_area = uint16_t(n);
}

// ---- lights --------------------------------------------------------------------------------------------------------
uint8_t (&ambient())[3] { return ref<uint8_t[3]>(0x5124c1); }
void put_color(Step& s, const uint8_t (&c)[3]) { for (int n = 0; n < 3; ++n) s.set(1 + n, c[n]); }
void take_color(const Step& s, int first, uint8_t (&c)[3]) { for (int n = 0; n < 3; ++n) c[n] = uint8_t(s.value(first + n)); }
void get_ambient(Step& s) { put_color(s, ambient()); }
void set_ambient(Step& s) { take_color(s, 1, ambient()); }
void create_point_light(Object& self, const int16_t* words) {                 // found, number, x, y, z, color, range
    struct Color { uint8_t parts[4]; };
    const uint32_t x = uint32_t(value_of(self, words[3])), y = uint16_t(value_of(self, words[4])), z = uint32_t(value_of(self, words[5]));
    engine::Shared<Color> color;
    for (int n = 0; n < 3; ++n) color->parts[n] = uint8_t(value_of(self, words[6 + n]));
    const engine::Shared<uint16_t> number;
    const uint32_t good = engine::call(0x412d24, {.eax = x, .ecx = color.at(), .edx = y, .ebx = z}, {uint32_t(value_of(self, words[9])), number.at()});
    assign(self, words[1], int16_t(good));
    if (good) assign(self, words[2], int16_t(*number));
}
void create_light(Step& s) { create_point_light(s.self, s.words); }
void remove_light(Step& s) { point_light(s.value(1)).used = 0; }
void move_light(Step& s) {
    PointLight& l = point_light(s.value(1));
    l.x = int16_t(s.value(2)); l.y = int16_t(s.value(3)); l.z = int16_t(s.value(4));
}
void get_light(Step& s) { put_color(s, point_light(s.value(4)).color); }
void set_light(Step& s) { take_color(s, 2, point_light(s.value(1)).color); }
void set_range(Step& s) { point_light(s.value(1)).range = uint16_t(s.value(2)); }
void create_light_area(Object& self, const int16_t* words) {                  // count, found, number, color, bottom, height, corners
    struct Color { uint8_t parts[4]; };
    engine::Shared<Color> color;
    for (int n = 0; n < 3; ++n) color->parts[n] = uint8_t(value_of(self, words[4 + n]));
    const int count = uint8_t((words[1] - 7) / 2);
    Point* const corners = ptr<Point>(kLightCorners);
    for (int n = 0; n < count; ++n) corners[n] = {uint16_t(value_of(self, words[9 + 2 * n])), uint16_t(value_of(self, words[10 + 2 * n]))};
    const int bottom = value_of(self, words[7]), top = bottom + value_of(self, words[8]);
    const engine::Shared<uint16_t> number;
    const uint32_t good = engine::call(0x412d80, {.eax = uint16_t(bottom), .ecx = kLightCorners, .edx = uint32_t(top), .ebx = uint32_t(count)}, {color.at(), number.at()});
    assign(self, words[2], int16_t(good));
    if (good) assign(self, words[3], int16_t(*number));
}
void create_light_area_here(Step& s) { create_light_area(s.self, s.words); }
void remove_light_area(Step& s) { light_area(s.value(1)).used = 0; }
void enable_light_area(Step& s) { Area& a = light_area(s.value(1)); a.solid = uint32_t(s.full_value(2)); }
void get_light_area(Step& s) { put_color(s, color_of(light_area(s.value(4)))); }
void set_light_area(Step& s) { take_color(s, 2, color_of(light_area(s.value(1)))); }
void id_of_light_area(Step& s) { s.set(1, light_area(s.value(2)).id); }

// ---- the map and the view -------------------------------------------------------------------------------------------
constexpr addr kMap = 0x50ed20;
void set_tile(Step& s) {                  // 0: none
    const int x = s.value(1), y = s.value(2), tile = s.value(3);
    uint32_t& cell = ref<uint32_t>(map().cells + addr(x + y * map().columns) * 4);
    const bool outline_changes = !tile || !cell;
    cell = uint32_t(tile);
    if (outline_changes) engine::call(0x429de8, {.eax = kMap});
}
addr& followed(int n) { return ref<addr>(0x512458 + addr(n) * 4); }
uint16_t& followed_number() { return ref<uint16_t>(0x51246e); }
void follow(addr o) { followed(0) = o; }
void follow_too(addr o) { followed(followed_number()++) = o; }
bool stop_following(addr o) {
    const int count = followed_number();
    int n = 0;
    while (n < count && followed(n) != o) ++n;
    if (n == count) return false;
    for (; n < count - 1; ++n) followed(n) = followed(n + 1);
    if (count > 1) followed_number() = uint16_t(count - 1);   // the last one stays
    return true;
}
template <auto F> void with_object(Step& s) { F(guest::to_guest(&object(s.value(1)))); }
void move_view(Step&) { engine::call(0x42a910); }

constexpr Entry kEntries[] = {
    {60, with_object<follow>}, {61, with_object<follow_too>}, {62, with_object<stop_following>}, {63, move_view}, {69, set_tile},
    {117, create}, {118, create}, {119, create_copy}, {120, remove}, {121, copy}, {122, enable}, {123, move<any_area>}, {124, rotate},
    {125, get<&Area::top>}, {126, get<&Area::bottom>}, {127, at_point}, {128, is_point_inside}, {129, get<&Area::solid>}, {130, number_of_id<any_area, kAreas>},
    {131, get<&Area::id>}, {132, first}, {133, last}, {134, next}, {135, previous},
    {136, get_ambient}, {137, set_ambient}, {138, create_light}, {139, remove_light}, {140, move_light}, {141, get_light}, {142, set_light}, {143, set_range},
    {144, create_light_area_here}, {145, remove_light_area}, {146, enable_light_area}, {147, move<light_area>}, {148, get_light_area}, {149, set_light_area},
    {150, number_of_id<light_area, kLightAreas>}, {151, id_of_light_area}, {172, set_mask<false>}, {173, set_mask<true>}, {174, set_shadow},
};

template <auto F> void on_create(guest::Call& c) { F(ref<Object>(c.r.eax), ptr<const int16_t>(c.r.edx)); }
void vary_followed(std::mt19937& random, guest::Regs& r) {
    followed_number() = uint16_t(random() % (kFollowed + 1));
    for (int n = 0; n < kFollowed; ++n) followed(n) = guest::to_guest(&object(int(random() % 6)));
    r.eax = guest::to_guest(&object(int(random() % 6)));
}
constexpr Function kFunctions[] = {
    {.where = 0x41cc8c, .name = "create an area", .run = on_create<create_area>, .prologue = 5, .result = 0, .prove = rehearsal::proof<0x41cc8c, on_create<create_area>, 0>},
    {.where = 0x41d974, .name = "create a light", .run = on_create<create_point_light>, .prologue = 5, .result = 0, .prove = rehearsal::proof<0x41d974, on_create<create_point_light>, 0>},
    {.where = 0x41da50, .name = "create a light area", .run = on_create<create_light_area>, .prologue = 5, .result = 0, .prove = rehearsal::proof<0x41da50, on_create<create_light_area>, 0>},
    {.where = 0x412a2c, .name = "move an area", .run = [](guest::Call& c) { move_area(ref<Area>(c.r.eax), int32_t(c.r.edx), int32_t(c.r.ebx), int32_t(c.r.ecx)); }, .prologue = 6, .result = 0},
    {.where = 0x42a348, .name = "follow an object", .run = [](guest::Call& c) { follow(c.r.eax); c.r.eax = 1; }, .prologue = 5},
    {.where = 0x42a354, .name = "follow an object too", .run = [](guest::Call& c) { follow_too(c.r.eax); c.r.eax = 1; }, .prologue = 10},
    {.where = 0x42a37c, .name = "stop following an object", .run = [](guest::Call& c) { c.r.eax = stop_following(c.r.eax); }, .prologue = 11, .vary = vary_followed},
};
} // namespace
std::span<const Entry> place_operations() { return kEntries; }
std::span<const Function> place_functions() { return kFunctions; }
} // namespace ijh::port::script
