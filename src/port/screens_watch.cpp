#include "port/screens_watch.h"
#include "port/script_rehearsal.h"
#include <algorithm>
#include <format>
#include <iterator>
#include <string>

namespace ijh::port::watch {
using namespace guest;
namespace {
constexpr addr kDirectDraw = 0x447088, kShownSurface = 0x512a54, kMouse = 0x469398;
addr g_pretended = 0;                     // a surface that does nothing, for those that are made in a rehearsal

struct Description { uint32_t size, flags, height, width, pitch, buffers, unused[3]; addr pixels; uint32_t more[16]; uint32_t caps; };   // DDSURFACEDESC
static_assert(sizeof(Description) == 0x6c && offsetof(Description, pixels) == 0x24 && offsetof(Description, caps) == 0x68);
struct State { int32_t x, y, z; uint8_t buttons[4]; };                         // DIMOUSESTATE

uint32_t make(const uint32_t* a, uint32_t) { ref<addr>(a[2]) = g_pretended; return 0; }
uint32_t same(const uint32_t* a, uint32_t) { ref<addr>(a[2]) = a[0]; return 0; }
uint32_t lock(const uint32_t* a, uint32_t chance) {
    auto& d = ref<Description>(a[2]);
    d.width = 1 + chance % 1000; d.height = 1 + (chance >> 10) % 1000; d.pitch = d.width * 2; d.pixels = 0x10000 + (chance >> 4 & 0xffff0);
    return 0;
}
uint32_t mouse(const uint32_t* a, uint32_t chance) {
    ref<State>(a[2]) = {int32_t(chance % 81) - 40, int32_t(chance >> 8 & 63) - 32, 0, {uint8_t(chance >> 16), uint8_t(chance >> 24), 0, 0}};
    return 0;
}
uint32_t good(const uint32_t*, uint32_t) { return 0; }

// One letter per argument after the object: n number, r rectangle, d description, . what only the original has or what the call fills in.
struct Known { Method method; addr holder; bool through; uint32_t offset; const char* name; const char* arguments; uint32_t (*invent)(const uint32_t*, uint32_t); };
constexpr Known kKnown[] = {              // holder: where the program has such an object; through: by way of another pointer
    {Method::MakeSurface, kDirectDraw, false, 0x18, "make a surface", "d.n", make},
    {Method::OtherVersion, kShownSurface, true, 0x00, "other version", "..", same},
    {Method::Release, kShownSurface, true, 0x08, "release", "", good},
    {Method::CopyFast, kShownSurface, true, 0x1c, "copy", "nnnrn", good},
    {Method::Flip, kShownSurface, true, 0x2c, "flip", "nn", good},
    {Method::Lock, kShownSurface, true, 0x64, "lock", "n.nn", lock},
    {Method::Unlock, kShownSurface, true, 0x80, "unlock", "n", good},
    {Method::MouseState, kMouse, false, 0x24, "state of the mouse", "n.", mouse},
};
const Known& known(Method m) { return *std::ranges::find(kKnown, m, &Known::method); }
addr g_real[std::size(kKnown)];

std::string describe(const Known& k, const uint32_t* a) {
    std::string s = std::format("{} {:#x}", k.name, a[0]);
    for (const char* c = k.arguments; *c; ++c) {
        const uint32_t v = *++a;
        if (*c == 'n') s += std::format(" {:#x}", v);
        if (*c == 'r') { const auto& r = ref<int32_t[4]>(v); s += std::format(" [{} {} {} {}]", r[0], r[1], r[2], r[3]); }
        if (*c == 'd') { const auto& d = ref<Description>(v); s += std::format(" [{} {:#x} {}x{} {} {:#x}]", d.size, d.flags, d.width, d.height, d.buffers, d.caps); }
    }
    return s;
}
void on_call(Call& c) {
    const auto k = std::ranges::find(kKnown, c.name, &Known::name);
    if (rehearsal::silent()) {            // ours does not ask for other versions of a surface
        c.r.eax = k->invent(c.args, k->method == Method::OtherVersion ? 0 : *rehearsal::note(describe(*k, c.args)));
        return;
    }
    const uint32_t* const a = c.args;
    const addr real = g_real[k - kKnown];
    switch (std::char_traits<char>::length(k->arguments)) {
    case 0: c.r.eax = guest::call(real, {a[0]}); return;
    case 1: c.r.eax = guest::call(real, {a[0], a[1]}); return;
    case 2: c.r.eax = guest::call(real, {a[0], a[1], a[2]}); return;
    case 3: c.r.eax = guest::call(real, {a[0], a[1], a[2], a[3]}); return;
    case 4: c.r.eax = guest::call(real, {a[0], a[1], a[2], a[3], a[4]}); return;
    default: c.r.eax = guest::call(real, {a[0], a[1], a[2], a[3], a[4], a[5]}); return;
    }
}
} // namespace

uint32_t call(Method m, std::initializer_list<uint32_t> a) {
    const Known& k = known(m);
    if (rehearsal::active()) return k.invent(a.begin(), *rehearsal::note(describe(k, a.begin())));
    return guest::call(ref<addr>(ref<addr>(*a.begin()) + k.offset), a);
}
void begin() {
    for (const Known& k : kKnown) {
        addr& real = g_real[&k - kKnown];
        addr object = real ? 0 : ref<addr>(k.holder);
        if (object && k.through) object = ref<addr>(object);
        if (!object) continue;
        addr& entry = ref<addr>(ref<addr>(object) + k.offset);
        real = entry;
        entry = make_thunk(k.name, &on_call, uint32_t(std::char_traits<char>::length(k.arguments) + 1) * 4);
        if (k.through && !g_pretended) { g_pretended = alloc(16); ref<addr>(g_pretended) = ref<addr>(object); }
    }
}
} // namespace ijh::port::watch
