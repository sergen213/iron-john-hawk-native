#pragma once
#include <cstdint>

namespace ijh::enhance {
// Colours only, alpha is ignored and comes out as 255. `source` points to the pixel (0, 0) of a picture with at least two readable
// pixels around it.
void xbrz(const uint32_t* source, int stride, int w, int h, int factor, uint32_t* out);
} // namespace ijh::enhance
