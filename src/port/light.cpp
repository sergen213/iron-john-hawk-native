#include "port/data.h"
#include "port/port.h"

namespace ijh::port {
namespace {
// The colours of an object's present animation under the light that falls on it, ready for the screen.
void light_palette(Object& o) {
    const auto& colours = object_class(o.object_class).animations.get()[o.animation].palette;
    const PixelFormat f = screen_format();
    const auto lit = [](int colour, uint8_t light) { return (colour & 31) * (light + 1) >> 8; };
    for (int n = 0; n < 256; ++n) {
        const uint16_t c = colours.get()[n];
        o.lit_palette[n] = uint16_t(lit(c >> 10, o.light[0]) << f.red | lit(c >> 5, o.light[1]) << f.green | lit(c, o.light[2]) << f.blue);
    }
}

constexpr Function kFunctions[] = {
    {.where = 0x40fa94, .name = "light palette", .run = [](guest::Call& c) { light_palette(ref<Object>(c.r.eax)); }, .prologue = 5, .result = 0,
     .vary = [](std::mt19937& r, guest::Regs& regs) { for (uint8_t& l : ref<Object>(regs.eax).light) l = uint8_t(r()); }},
};
} // namespace

std::span<const Function> light() { return kFunctions; }
} // namespace ijh::port
