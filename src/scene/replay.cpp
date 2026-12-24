#include "scene/replay.h"

namespace ijh::scene {
namespace {
// The RGB565 routines at 0x4026cc, 0x402728 and 0x4027dc. They clear bit 6 where bit 5 is meant, which has to be kept.
uint16_t blend(uint16_t below, uint16_t s, Mix mix) {
    switch (mix) {
    case Mix::Opaque: return s;
    case Mix::Half: return uint16_t(((below & 0xf7beu) + (s & 0xf7beu)) >> 1);
    case Mix::Shadow: return uint16_t((below & 0xf7be) >> 1);
    case Mix::Add: {
        uint32_t v = (below & 0xf7beu) + (s & 0xf7beu);
        if (v & 0x10000) v |= 0xf000;
        if (v & 0x0800) v |= 0x0780;
        if (v & 0x0020) v |= 0x001e;
        return uint16_t(v);
    }
    }
    return s;
}
void draw(const Sprite& s, int w, int h, std::vector<uint16_t>& out) {
    const Image& i = *s.image;
    for (int y = 0; y < i.h; ++y) {
        const int ty = s.y + y;
        if (ty < 0 || ty >= h || (s.clip_w && (ty < s.clip_y || ty >= s.clip_y + s.clip_h))) continue;
        for (int x = 0; x < i.w; ++x) {
            const int tx = s.mirrored ? s.x + i.w - 1 - x : s.x + x;
            const uint32_t v = i.rgba[size_t(y) * size_t(i.w) + size_t(x)];
            if (tx < 0 || tx >= w || !(v >> 24) || (s.clip_w && (tx < s.clip_x || tx >= s.clip_x + s.clip_w))) continue;
            uint16_t& to = out[size_t(ty) * size_t(w) + size_t(tx)];
            uint16_t c = to_565(v, s.light, i.five_bits);
            if (y == s.scan_row && s.mix == Mix::Opaque) c &= 0x3ff;
            to = blend(to, c, s.mix);
        }
    }
}
} // namespace

uint16_t to_565(uint32_t v, const std::array<uint8_t, 3>& l, bool five_bits) {
    if (!five_bits && l[0] == 255 && l[1] == 255 && l[2] == 255) return uint16_t((v >> 3 & 31) << 11 | (v >> 10 & 63) << 5 | (v >> 19 & 31));
    const uint32_t r = (v >> 3 & 31) * (l[0] + 1u) >> 8, g = (v >> 11 & 31) * (l[1] + 1u) >> 8, b = (v >> 19 & 31) * (l[2] + 1u) >> 8; // 0x40fa94
    return uint16_t(r << 11 | g << 6 | b);
}
void replay(const Scene& s, std::vector<uint16_t>& out) {
    out.assign(size_t(s.width) * size_t(s.height), 0);
    for (const auto& t : s.tiles) draw(t, s.width, s.height, out);
    for (const auto& t : s.sprites) draw(t, s.width, s.height, out);
}
} // namespace ijh::scene
