#pragma once
// What stands beside a menu page in a window of another shape: the page's own edges mirrored outwards, soft and darker.
#include <cstdint>
#include <vector>

namespace ijh::app {
inline constexpr int kBackdropCell = 8; // game pixels per pixel of a backdrop
struct Backdrop { std::vector<uint32_t> pixels; /* RGBA8 */ int w = 0, h = 0; };
// A page of w x h RGB565 pixels in the middle of `around_w` x `around_h` game pixels, which may be smaller in one direction.
Backdrop make_backdrop(const uint16_t* page, int stride, int w, int h, double around_w, double around_h);
} // namespace ijh::app
