#pragma once
// Names of pictures by content. The running game (src/scene) and the preprocessing of an installation must agree on
// them, so both build them here. A change makes every stored enhancement useless: raise kKeyVersion then.
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace ijh::enhance {
constexpr uint32_t kKeyVersion = 1;

inline uint64_t hash(const void* data, size_t n, uint64_t h) { // wyhash-like
    const auto* p = static_cast<const uint8_t*>(data);
    const auto mix = [](uint64_t a, uint64_t b) { const auto r = static_cast<unsigned __int128>(a) * b; return uint64_t(r) ^ uint64_t(r >> 64); };
    h ^= n * 0x9e3779b97f4a7c15ull;
    while (n >= 16) { uint64_t a, b; std::memcpy(&a, p, 8); std::memcpy(&b, p + 8, 8); h = mix(a ^ 0xa0761d6478bd642full, b ^ h); p += 16; n -= 16; }
    uint64_t t[2] = {};
    if (n) std::memcpy(t, p, n);
    return mix(t[0] ^ 0xe7037ed1a0b428dbull, t[1] ^ h);
}

// A surface of the program: `type` as in its header, `data` as in its memory (16-bit pictures are RGB565 there).
// `palette` is only given for the coded types 4 and 6; `palette_555` tells its colour format.
inline uint64_t picture_key(uint32_t type, int w, int h, const void* data, size_t bytes, const uint16_t* palette, bool palette_555) {
    const uint64_t key = hash(data, bytes, uint64_t(type) << 48 | uint64_t(uint32_t(w)) << 24 | uint32_t(h) | uint64_t(palette_555) << 60);
    return palette ? hash(palette, 512, key) : key;
}

// A mask of the map: x1 and y1 as in the program's record. `cell(cx, cy)` gives the map's cell as int16_t, `level` is the
// program's level number. A row ends with the run that reaches the width; what follows the last row is not part of the mask.
struct MaskShape { int x0 = 0, y0 = 0, x1 = 0, y1 = 0; const uint16_t* rows = nullptr; const uint8_t* runs = nullptr; };
template <class Cell> uint64_t scenery_key(const MaskShape& m, int tile_w, int tile_h, uint16_t level, Cell cell) {
    const int w = m.x1 - m.x0, h = m.y1 - m.y0;
    uint64_t key = hash(m.rows, size_t(h) * 2, uint64_t(m.x0) << 48 | uint64_t(m.y0) << 32 | uint64_t(m.x1) << 16 | uint64_t(m.y1));
    size_t last = m.rows[h - 1];
    for (int x = 0; x < w && last < 0x20000;) x += m.runs[last++];
    key = hash(m.runs, last, key);
    for (int cy = m.y0 / tile_h; cy <= (m.y1 - 1) / tile_h; ++cy)
        for (int cx = m.x0 / tile_w; cx <= (m.x1 - 1) / tile_w; ++cx) { const int16_t v = cell(cx, cy); key = hash(&v, 2, key ^ level); }
    return key;
}
} // namespace ijh::enhance
