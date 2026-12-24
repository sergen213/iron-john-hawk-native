#include "port/areas.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include "port/blit.h"
#include "port/port.h"
#include "port/resources.h"
#include "port/script_math.h"

namespace ijh::port {
namespace {
constexpr int kAreas = 200, kLightAreas = 50, kLamps = 32, kObjects = 256;
constexpr double kPi = 3.14159;           // as exact as the original has it
constexpr double kUpright = std::bit_cast<double>(0x7feffffffffffffbull);   // the slope of a vertical side

Mask& mask_of(Area& a) { return reinterpret_cast<Mask&>(a.mask); }
const Mask& mask_of(const Area& a) { return reinterpret_cast<const Mask&>(a.mask); }
template <class F> std::optional<int> first_free(int count, F used) {
    for (int n = 0; n < count; ++n) if (!used(n)) return n;
    return {};
}
void begin(Area& a, int16_t bottom, int16_t top, std::span<const Corner> corners) {
    a.used = a.solid = 1;
    a.id = 0;
    a.bottom = bottom; a.top = top;
    a.corner_count = uint8_t(corners.size());
    std::ranges::copy(corners, a.corners);
}
void release_mask(Mask& m) {
    if (!m.there) return;
    resource::release(m.rows.value);
    resource::release(m.runs.value);
}
template <class T> void duplicate(guest::Ptr<const T>& to, const guest::Ptr<const T>& from, uint32_t bytes) {
    const addr copy = resource::allocate(bytes);
    std::memcpy(ptr(copy), from.get(), bytes);
    to.value = copy;
}
} // namespace

void measure(Area& a) {
    a.x0 = a.y0 = 0x7fff;
    a.x1 = a.y1 = 0;
    for (int k = 0; k < a.corner_count; ++k) {
        const Corner p = a.corners[k], q = a.corners[k + 1 < a.corner_count ? k + 1 : 0];
        a.x0 = std::min(a.x0, p.x); a.y0 = std::min(a.y0, p.y);
        if (p.x >= a.x1) a.x1 = int16_t(p.x + 1);
        if (p.y >= a.y1) a.y1 = int16_t(p.y + 1);
        const double dx = int16_t(q.x - p.x), dy = int16_t(q.y - p.y);
        a.slopes[k] = dx != 0 ? dy / dx : kUpright;
        a.angles[k] = x87::atan2_plus(dx, dy, kPi);
        a.lengths[k] = uint16_t(int(std::sqrt(dx * dx + dy * dy)));
    }
}

std::optional<int> add_area(int16_t bottom, int16_t top, std::span<const Corner> corners) {
    const auto n = first_free(kAreas, [](int k) { return area(k).used; });
    if (!n) return n;
    begin(area(*n), bottom, top, corners);
    mask_of(area(*n)).there = 0;
    measure(area(*n));
    return n;
}
std::optional<int> add_light_area(int16_t bottom, int16_t top, std::span<const Corner> corners, Color c) {
    const auto n = first_free(kLightAreas, [](int k) { return light_area(k).used; });
    if (!n) return n;
    begin(light_area(*n), bottom, top, corners);
    std::memcpy(light_area(*n).mask, &c, sizeof c);
    measure(light_area(*n));
    return n;
}
std::optional<int> add_lamp(uint16_t x, uint16_t y, uint16_t z, Color c, uint16_t range) {
    const auto n = first_free(kLamps, [](int k) { return lamp(k).used; });
    if (n) lamp(*n) = {1, x, y, z, {c.red, c.green, c.blue}, range};
    return n;
}

void copy_area(Area& to, const Area& from) {
    if (to.used) release_mask(mask_of(to));
    std::memcpy(&to, &from, sizeof to);
    Mask& m = mask_of(to);
    if (!m.there) return;
    duplicate(m.rows, mask_of(from).rows, m.row_count * 2u);
    duplicate(m.runs, mask_of(from).runs, m.run_count);
}
std::optional<int> add_copy(const Area& from) {
    const auto n = first_free(kAreas, [](int k) { return area(k).used; });
    if (n) copy_area(area(*n), from);
    return n;
}
void remove_area(uint16_t number) {
    release_mask(mask_of(area(number)));
    area(number).used = 0;
    for (int n = 0; n < kObjects; ++n) {
        Object& o = object(n);
        if (o.wall == number) o.wall = -1;
        if (o.floor == number) o.floor = -1;
    }
}

void turn_area(Area& a, int16_t x, int16_t y, double angle) {
    const double sine = x87::sine_times(angle, 1), cosine = x87::cosine_times(angle, 1);
    for (int k = 0; k < a.corner_count; ++k) {
        Corner& c = a.corners[k];
        const double dx = int16_t(c.x - x), dy = int16_t(c.y - y);
        c = {int16_t(int(dx * cosine - dy * sine) + x), int16_t(int(dx * sine + dy * cosine) + y)};
    }
    measure(a);
}

namespace {
void leave(guest::Call& c, addr where, std::optional<int> n) {
    c.r.eax = n.has_value();
    if (n) ref<uint16_t>(where) = uint16_t(*n);
}
std::span<const Corner> corners_at(addr a, uint32_t count) { return {ptr<const Corner>(a), uint8_t(count)}; }
int from(std::mt19937& bits, int a, int b) { return a + int(bits() % uint32_t(b - a + 1)); }
void vary_corners(std::mt19937& bits, guest::Call& c) {   // eax bottom, edx top, bl count, ecx corners
    c.r.ebx = uint32_t(from(bits, 0, 30)); c.r.eax = bits(); c.r.edx = bits();
    for (Corner* p = ptr<Corner>(c.r.ecx); p < ptr<Corner>(c.r.ecx) + uint8_t(c.r.ebx); ++p)
        *p = {int16_t(from(bits, -50, 50) * 20), int16_t(from(bits, 0, 9) ? from(bits, 0, 3000) : from(bits, -32768, 32767))};
}
addr vary_area(std::mt19937& bits) { return 0x4c12e8 + addr(from(bits, 0, kAreas - 1)) * addr(sizeof(Area)); }

constexpr Function kFunctions[] = {
    {.where = 0x41261c, .name = "new area", .run = [](guest::Call& c) { leave(c, c.args[0], add_area(int16_t(c.r.eax), int16_t(c.r.edx), corners_at(c.r.ecx, c.r.ebx))); },
     .prologue = 5, .stack_arguments = 1, .callee_pops = true, .output = [](const guest::Call& c) { return Function::Output{c.args[0], 2}; }, .vary_call = vary_corners, .variations = 1000,
     .probe = [](guest::Call& c, addr memory) { c.r.ecx = 0x50e7ac; c.args[0] = memory; }},
    {.where = 0x412d80, .name = "new light area", .run = [](guest::Call& c) {
         leave(c, c.args[1], add_light_area(int16_t(c.r.eax), int16_t(c.r.edx), corners_at(c.r.ecx, c.r.ebx), ref<Color>(c.args[0])));
     }, .prologue = 5, .stack_arguments = 2, .callee_pops = true, .output = [](const guest::Call& c) { return Function::Output{c.args[1], 2}; }, .vary_call = vary_corners, .variations = 1000,
     .probe = [](guest::Call& c, addr memory) { c.r.ecx = 0x50e7ac; c.args[0] = memory + 8; c.args[1] = memory; }},
    {.where = 0x412d24, .name = "new lamp", .run = [](guest::Call& c) {
         leave(c, c.args[1], add_lamp(uint16_t(c.r.eax), uint16_t(c.r.edx), uint16_t(c.r.ebx), ref<Color>(c.r.ecx), uint16_t(c.args[0])));
     }, .prologue = 6, .stack_arguments = 2, .callee_pops = true, .output = [](const guest::Call& c) { return Function::Output{c.args[1], 2}; },
     .vary_call = [](std::mt19937& bits, guest::Call& c) {
         for (int n = 0; n < kLamps; ++n) lamp(n).used = from(bits, 0, 9) != 0;
         c.r.eax = bits(); c.r.edx = bits(); c.r.ebx = bits(); c.args[0] = bits(); ref<uint32_t>(c.r.ecx) = bits();
     }, .variations = 300, .probe = [](guest::Call& c, addr memory) { c.r.ecx = memory + 8; c.args[1] = memory; }},
    {.where = 0x412880, .name = "copy an area", .run = [](guest::Call& c) { copy_area(ref<Area>(c.r.eax), ref<Area>(c.r.edx)); }, .prologue = 6, .result = 0,
     .vary = [](std::mt19937& bits, guest::Regs& r) { r.eax = vary_area(bits); do r.edx = vary_area(bits); while (r.edx == r.eax); }, .variations = 300, .probe = [](guest::Call&, addr) {}},
    {.where = 0x41294c, .name = "new copy of an area", .run = [](guest::Call& c) { leave(c, c.r.edx, add_copy(ref<Area>(c.r.eax))); }, .prologue = 5,
     .output = [](const guest::Call& c) { return Function::Output{c.r.edx, 2}; }, .vary = [](std::mt19937& bits, guest::Regs& r) { r.eax = vary_area(bits); }, .variations = 300, .probe = [](guest::Call& c, addr memory) { c.r.edx = memory; }},
    {.where = 0x412990, .name = "remove an area", .run = [](guest::Call& c) { remove_area(uint16_t(c.r.eax)); }, .prologue = 5, .result = 0,
     .vary = [](std::mt19937& bits, guest::Regs& r) {
         r.eax = uint32_t(from(bits, 0, kAreas - 1));
         for (int n = 0; n < 20; ++n) { Object& o = object(from(bits, 0, kObjects - 1)); o.wall = from(bits, 0, 1) ? int16_t(r.eax) : o.wall; o.floor = from(bits, 0, 1) ? int16_t(r.eax) : o.floor; }
     }, .variations = 300, .probe = [](guest::Call&, addr) {}},
    {.where = 0x412a94, .name = "turn an area", .run = [](guest::Call& c) { turn_area(ref<Area>(c.r.eax), int16_t(c.r.edx), int16_t(c.r.ebx), std::bit_cast<double>(uint64_t(c.args[1]) << 32 | c.args[0])); },
     .prologue = 6, .stack_arguments = 2, .callee_pops = true, .result = 0,
     .vary_call = [](std::mt19937& bits, guest::Call& c) {
         c.r.eax = vary_area(bits); c.r.edx = uint32_t(from(bits, 0, 4000)); c.r.ebx = uint32_t(from(bits, 0, 4000));
         const uint64_t angle = std::bit_cast<uint64_t>(from(bits, -720, 720) * 3.14159 / 180);
         c.args[0] = uint32_t(angle); c.args[1] = uint32_t(angle >> 32);
     }, .variations = 2000, .probe = [](guest::Call&, addr) {}},
};
} // namespace

std::span<const Function> areas() { return kFunctions; }
} // namespace ijh::port
