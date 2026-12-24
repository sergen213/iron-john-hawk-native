#include "port/blit.h"
#include <algorithm>
#include <cstring>

namespace ijh::port {
namespace {
uint16_t word(const uint8_t* p) { uint16_t v; std::memcpy(&v, p, 2); return v; }
} // namespace

void cut_image(int x, int y, const resource::Surface& s, const Effects* e, Place place) {
    Piece piece;
    addr palette = s.palette;
    bool mirrored = false;
    if (e) {
        const uint16_t flags = uint16_t(e->flags | (e->mixed ? e->mix_flags | Piece::Mixed : 0) | (e->mirrored ? Piece::Mirrored : 0));
        piece.flags = uint8_t(flags);
        mirrored = flags & Piece::Mirrored;
        x = int16_t(x + e->dx); y = int16_t(y + e->dy);
        if (e->palette) palette = e->palette.value;
    }
    x = int16_t(x - s.origin_x); y = int16_t(y - s.origin_y);
    const int width = uint16_t(s.w), right = x + width, bottom = y + uint16_t(s.h);
    const uint8_t* p = ptr<const uint8_t>(s.pixels);
    const uint8_t* const end = p + s.bytes;
    const auto put = [&](int at, int row, int count) { piece.count = int16_t(count); place(at, row, piece); };

    if (s.type == 1 || s.type == 2) {     // plain pixels
        piece.kind = Piece::Pixels;
        for (int row = y; row < bottom; ++row, p += s.w * 2) { piece.data = p; put(x, row, width); }
    } else if (s.type == 3) {             // words: gaps, pixels and filled runs
        for (int row = y; row < bottom && p < end; ++row)
            for (int at = x; at < right && p < end;) {
                const uint16_t op = word(p);
                if (op == 0) { at += word(p + 2); p += 4; }
                else if (op == 0x29a) p += 2;
                else {
                    const int n = word(p + 2);
                    if (op == 1) { piece.kind = Piece::Pixels; piece.data = p + 4; put(at, row, n); p += 4 + n * 2; }
                    else { piece.kind = Piece::Filled; piece.colour = word(p + 4); put(at, row, n); p += 6; }
                    at += n;
                }
            }
    } else if (s.type == 4 || s.type == 6) { // bytes: gaps and runs of palette numbers, with short and long lengths
        piece.kind = Piece::Coloured;
        piece.palette = ptr<const uint16_t>(palette);
        for (int row = y; row < bottom && p < end; ++row) {
            // Scanned from this row on. The original has never taken the mark off again for the rows below.
            if (e && e->scanned && row - y == e->scan_row) piece.flags |= Piece::Scanned;
            int at = mirrored ? right : x;
            while ((mirrored ? at > x : at < right) && p < end) {
                const uint8_t op = *p & 3;    // the other bits tell the regions of type 6 apart
                const bool is_long = op & 1;
                const int n = is_long ? word(p + 1) : p[1];
                p += is_long ? 3 : 2;
                if (mirrored) at -= n;
                if (op & 2) { piece.data = p; put(at, row, n); p += n; }
                if (!mirrored) at += n;
            }
        }
    } else if (s.type == 5) {             // a shadow: by turns gap and run
        piece.kind = Piece::Filled;
        for (int row = y; row < bottom && p < end; ++row) {
            int at = mirrored ? right : x;
            while ((mirrored ? at > x : at < right) && p < end) {
                const int gap = p[0], n = p[1];
                p += 2;
                if (mirrored) { at -= gap + n; put(at, row, n); }
                else { put(at + gap, row, n); at += gap + n; }
            }
        }
    }
}

void cut_map(const Mask& m, int x0, int y0, int x1, int y1, Place place) {
    x0 = std::max<int>(x0, m.x0); y0 = std::max<int>(y0, m.y0);
    x1 = std::min<int>(x1, m.x1); y1 = std::min<int>(y1, m.y1);
    const int camera_x = port::camera_x(), camera_y = port::camera_y();
    // The part of the screen that may be drawn to
    if (x0 - camera_x > ref<int32_t>(0x447064) || y0 - camera_y > ref<int32_t>(0x447068)) return;
    if (x1 - camera_x < ref<int32_t>(0x44705c) || y1 - camera_y < ref<int32_t>(0x447060)) return;
    const Map& map = port::map();
    const int tw = map.tile_w, th = map.tile_h;
    x0 = std::max(x0, camera_x); y0 = std::max(y0, camera_y);
    x1 = std::min({x1, camera_x + view().width, map.columns * tw}); y1 = std::min({y1, camera_y + view().height, map.rows * th});
    if (x0 >= x1 || y0 >= y1) return;

    Piece piece;
    piece.kind = Piece::Pixels;
    for (int y = y0; y < y1; ++y) {
        const uint8_t* run = m.runs.get() + m.rows.get()[y - m.y0];
        bool inside = true;
        for (int at = m.x0; at <= m.x1; inside = !inside) {
            const int next = at + *run++;
            const int from = std::max(at, x0), to = std::min(next, x1);
            at = next;
            if (!inside) continue;
            for (int x = from, n; x < to; x += n) {
                n = std::min(tw - x % tw, to - x);
                const int16_t cell = ref<int16_t>(map.cells + addr(y / th * map.columns + x / tw) * 4);
                if (cell <= 0) continue;
                const Tile tile(cell);
                piece.data = ptr<const uint8_t>(tile->pixels) + (y % th) * int(tile->w) * 2 + x % tw * 2;
                piece.count = int16_t(n);
                place(x - camera_x, y - camera_y, piece);
            }
        }
    }
}
} // namespace ijh::port
