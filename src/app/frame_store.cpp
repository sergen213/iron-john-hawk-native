#include "app/frame_store.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace ijh::app {
int page_width(const Picture& p, const std::vector<uint16_t>& level) {
    if (p.bpp != 16 || p.width <= 640 || p.film) return p.width;
    const size_t w = size_t(p.width), h = size_t(p.height);
    if (level.size() != w * h) return 640;
    const auto* now = reinterpret_cast<const uint16_t*>(p.pixels.data());
    size_t changed = 0;
    for (size_t y = 0; y < h; ++y) {
        const uint16_t *row = now + y * w, *before = level.data() + y * w;
        if (!std::equal(row + 640, row + w, before + 640)) return 640;
        for (size_t x = 0; x < 640; ++x) changed += row[x] != before[x];
    }
    return changed <= 640 * h * 3 / 4 ? p.width : 640;
}
bool continues_right(const Picture& p, int width) {
    constexpr int kStrip = 16;
    if (p.bpp != 16 || p.film || width > p.width || width < 2 * kStrip) return false;
    const auto* px = reinterpret_cast<const uint16_t*>(p.pixels.data());
    const auto near = [](uint16_t a, uint16_t b) { return std::abs((a >> 11) - (b >> 11)) <= 2 && std::abs((a >> 5 & 63) - (b >> 5 & 63)) <= 4 && std::abs((a & 31) - (b & 31)) <= 2; };
    const auto plain = [&](int edge, int first) {
        for (int y = 0; y < p.height; ++y) {
            const uint16_t* row = px + size_t(y) * size_t(p.width);
            if (y && !near(row[edge], row[edge - p.width])) return false;
            for (int x = first; x < first + kStrip; ++x) if (!near(row[x], row[edge])) return false;
        }
        return true;
    };
    return plain(width - 1, width - kStrip) && !plain(0, 0);
}
bool FrameStore::store(const win32::Frame& f, bool film) {
    ++stored_;
    std::lock_guard l(mutex_);
    const size_t row = size_t(f.width) * size_t(f.bpp / 8);
    bool different = latest_.width != f.width || latest_.height != f.height || latest_.bpp != f.bpp;
    if (different) { latest_.pixels.assign(row * size_t(f.height), 0); latest_.width = f.width; latest_.height = f.height; latest_.bpp = f.bpp; }
    for (int y = 0; y < f.height; ++y) {
        uint8_t* to = latest_.pixels.data() + size_t(y) * row;
        const uint8_t* from = f.pixels + ptrdiff_t(y) * f.pitch;
        if (!different && std::memcmp(to, from, row) == 0) continue;
        different = true;
        std::memcpy(to, from, row);
    }
    if (!different) return false;
    latest_.film = film;
    latest_.sequence = ++changed_;
    cv_.notify_all();
    return true;
}
bool FrameStore::take(Picture& out) {
    std::lock_guard l(mutex_);
    if (latest_.sequence == out.sequence) return false;
    out = latest_; // same size after the first frame, so no allocation
    return true;
}
bool FrameStore::wait_change(uint64_t after, std::chrono::milliseconds t) {
    std::unique_lock l(mutex_);
    return cv_.wait_for(l, t, [&] { return latest_.sequence > after; });
}
} // namespace ijh::app
