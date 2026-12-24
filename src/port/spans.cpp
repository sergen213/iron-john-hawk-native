#include "port/spans.h"
#include <cstring>

namespace ijh::port {
Piece* Spans::make(const Piece& p) {
    if (used_ == pool_.size()) pool_.emplace_back();
    Piece* const n = &pool_[used_++];
    *n = p;
    n->next = nullptr;
    return n;
}
void Spans::reset(int width, int height) {
    width_ = width; used_ = 0;
    lines_.assign(size_t(height), nullptr);
    for (Piece*& line : lines_) { line = make({}); line->count = int16_t(width); }
}
void Spans::remove(int y, Piece* before) {
    Piece*& place = before ? before->next : lines_[size_t(y)];
    place = place->next;
}

void Spans::insert(int x, int y, Piece s) {
    if (y < 0 || y >= height() || s.count + x <= 0 || x >= width_) return;
    const bool mixed = s.flags & Piece::Mixed;
    Piece* last_below = nullptr;
    const auto lay_below = [&](const Piece& p) {
        Piece* const n = make(p);
        if (last_below) last_below->next = n; else s.below = n;
        last_below = n;
        return n;
    };
    if (mixed) s.below = nullptr;
    if (x < 0) {
        s.skip = int16_t(s.skip - x);
        s.count = int16_t(s.count - s.skip);
        if (mixed) { Piece gap; gap.count = int16_t(-x); lay_below(gap); }  // keeps the places of what follows
        x = 0;
    }
    if (s.count + x >= width_) { const int16_t shown = int16_t(width_ - x); s.cut = uint16_t(s.cut + s.count - shown); s.count = shown; }
    if (s.count <= 0) return;

    Piece *before = nullptr, *p = lines_[size_t(y)];
    int start = 0;
    while (p && p->count + start <= x) { start += p->count; before = p; p = p->next; }
    if (!p) return;
    const int length = p->count, into = x - start, end = x + s.count;
    if (mixed) {
        Piece* const n = lay_below(*p);
        if (end < start + length) { n->cut = uint16_t(n->cut + n->count - (end - start)); n->count = int16_t(end - start); }
        n->skip = int16_t(n->skip + into); n->count = int16_t(n->count - into);
    }
    p->count = int16_t(into);
    p->cut = uint16_t(p->cut + length - into);
    Piece* const placed = make(s);
    placed->next = p->next; p->next = placed;

    if (s.count < length - into) {        // within one piece: its rest goes on behind
        Piece* const rest = make(*p);
        rest->next = placed->next; placed->next = rest;
        rest->cut = uint16_t(rest->cut - (length - rest->count));
        rest->count = int16_t(length - (s.count + into));
        rest->skip = int16_t(rest->skip + s.count + into);
        if (!p->count) remove(y, before);
        return;
    }
    if (!p->count) remove(y, before);
    start += length;
    while (placed->next && start + placed->next->count < end) {
        if (mixed) lay_below(*placed->next);
        start += placed->next->count;
        remove(y, placed);
    }
    if (Piece* const q = placed->next) {
        const int hidden = end - start;
        if (mixed) { Piece* const n = lay_below(*q); n->cut = uint16_t(n->cut + n->count - hidden); n->count = int16_t(hidden); }
        q->skip = int16_t(q->skip + hidden); q->count = int16_t(q->count - hidden);
    }
}

namespace {
void paint_plain(uint16_t* to, const Piece& p) {
    const int n = uint16_t(p.count);
    const uint16_t keep = p.flags & Piece::Scanned ? 0x3ff : 0xffff;  // a scanned line loses its red and half of its green
    switch (p.kind) {
    case Piece::Pixels: std::memcpy(to, reinterpret_cast<const uint16_t*>(p.data) + uint16_t(p.skip), size_t(n) * 2); break;
    case Piece::Filled: for (int k = 0; k < n; ++k) to[k] = p.colour; break;
    case Piece::Coloured:
        if (p.flags & Piece::Mirrored) for (int k = 0; k < n; ++k) to[n - 1 - k] = p.palette[p.data[p.cut + k]] & keep;
        else for (int k = 0; k < n; ++k) to[k] = p.palette[p.data[uint16_t(p.skip) + k]] & keep;
        break;
    case Piece::Nothing: break;
    }
}
// The three kinds of mixing, with what the original does at the ends of a piece. All of them leave out the lowest bit of red and
// blue and, by mistake, the second lowest of green.
void paint_half(uint16_t* to, const Piece& p) {
    for (int k = uint16_t(p.count) - 1; k >= 0; --k)
        to[k] = uint16_t(((p.palette[p.data[uint16_t(p.skip) + k]] & 0xf7beu) + (to[k] & 0xf7beu)) >> 1);
}
// In pairs from the end on. The last pair reaches one pixel beyond the piece, and the first one or two pixels get nothing.
void paint_add(uint16_t* to, const Piece& p) {
    const uint8_t* const from = p.data + uint16_t(p.skip);
    for (int k = uint16_t(p.count) - 1; k > 0; k -= 2) {
        const uint32_t added = p.palette[from[k]] | uint32_t(p.palette[from[k + 1]]) << 16;
        uint32_t below;
        std::memcpy(&below, to + k, 4);
        const uint64_t sum = uint64_t(added & 0xf7bef7be) + (below & 0xf7bef7be);
        uint32_t v = uint32_t(sum);
        // Full where a colour overflows. Red of the left pixel overflows into the lowest blue of the right one. The test before
        // it looks at the wrong bit for blue, so that blue goes dark instead when nothing else overflows or happens to set a bit.
        if (sum >> 32) v |= 0xf0000000;
        if (v & 0x08410841) {
            if (v & 1u << 16) v |= 0xf000;
            if (v & 1u << 11) v |= 0x780;
            if (v & 1u << 5) v |= 0x1e;
            if (v & 1u << 27) v |= 0x7800000;
            if (v & 1u << 21) v |= 0x1e0000;
        }
        std::memcpy(to + k, &v, 4);
    }
}
// In fours, up to three pixels beyond the piece. The first four change places in pairs.
void paint_shadow(uint16_t* to, const Piece& p) {
    const auto dark = [](uint16_t v) { return uint16_t((v & 0xf7be) >> 1); };
    for (int k = uint16_t(p.count) >> 2; k > 0; --k) for (int i = 0; i < 4; ++i) to[k * 4 + i] = dark(to[k * 4 + i]);
    const uint16_t first[4] = {to[0], to[1], to[2], to[3]};
    to[0] = dark(first[1]); to[1] = dark(first[0]); to[2] = dark(first[3]); to[3] = dark(first[2]);
}

// A mistake of the original (0x431566): a filled piece below is painted with the length and the colour of the one above it. That one
// has a colour only if it is filled itself; otherwise the place holds the address of its palette.
void paint_covered_fill(uint16_t* to, const Piece& above) {
    Piece p = above;
    if (above.kind == Piece::Coloured) p.colour = uint16_t(reinterpret_cast<uintptr_t>(above.palette));
    p.kind = Piece::Filled;
    paint_plain(to, p);
}

void paint_mixed(uint16_t* to, const Piece& p) {
    // First what lies below: from the place where this piece begins to be shown, as far as it goes.
    const Piece* q = p.below;
    int at = 0;
    while (q && p.skip > at + q->count) { at += q->count; q = q->next; }
    if (q) {
        Piece first = *q;
        first.skip = int16_t(first.skip + p.skip - at); first.count = int16_t(first.count - (p.skip - at));
        uint16_t* place = to;
        // The count begins too low by what the first piece has lost, so that more may be painted than this piece covers. The
        // pieces after it are painted later and repair that.
        int done = at - p.skip;
        for (const Piece* now = &first; now && done < p.count;) {
            Piece shown = *now;
            done += shown.count;
            if (done > p.count) shown.count = int16_t(shown.count - (done - p.count));
            if (shown.count) {
                if (shown.flags & Piece::Mixed) paint_mixed(place, shown);
                else if (shown.kind == Piece::Filled) paint_covered_fill(place, p);
                else paint_plain(place, shown);
                place += shown.count;
            }
            now = now->next;
        }
    }
    if (p.kind == Piece::Filled) paint_shadow(to, p);
    else if (p.kind == Piece::Coloured) { if (p.flags & Piece::Adds) paint_add(to, p); else paint_half(to, p); }
}
} // namespace

void Spans::paint(uint8_t* pixels, int pitch) const {
    for (int y = 0; y + 1 < height(); ++y) {
        auto* to = reinterpret_cast<uint16_t*>(pixels + ptrdiff_t(y) * pitch);
        for (const Piece* p = lines_[size_t(y)]; p; p = p->next) {
            if (!p->count) continue;
            if (p->flags & Piece::Mixed) paint_mixed(to, *p); else paint_plain(to, *p);
            to += p->count;
        }
    }
}
} // namespace ijh::port
