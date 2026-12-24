#pragma once
// Where the game's picture lies in the window, in physical pixels. One mapping for drawing, mouse, controller and warps.
#include <algorithm>
#include <cmath>

namespace ijh::app {
struct Layout {
    double scale = 1, scale_y = 1, x = 0, y = 0;
    int view_x = 0, view_w = 800, view_h = 600;

    static Layout fit(int win_w, int win_h, int view_x, int view_w, int view_h, bool whole_scale) {
        Layout l;
        l.view_x = view_x; l.view_w = view_w; l.view_h = view_h;
        l.scale = std::min(double(win_w) / view_w, double(win_h) / view_h);
        if (whole_scale && l.scale >= 1) l.scale = std::floor(l.scale);
        l.x = std::round((win_w - view_w * l.scale) / 2);
        l.y = std::round((win_h - view_h * l.scale) / 2);
        l.scale_y = l.scale;
        return l;
    }
    // For a page whose right edge can be continued. In a wide window it stands at the left with its whole height. In one up to
    // 5:4 it fills the height too, as it did on the monitors of its time.
    static Layout fill(int win_w, int win_h, int view_w, int view_h) {
        Layout l = fit(win_w, win_h, 0, view_w, view_h, false);
        const double tall = double(win_h) / view_h;
        l.x = 0;
        if (tall <= l.scale * 1.281) { l.scale_y = tall; l.y = 0; }
        return l;
    }
    double guest_x(double px) const { return (px - x) / scale + view_x; }
    double guest_y(double py) const { return (py - y) / scale_y; }
    double window_x(double gx) const { return x + (gx - view_x) * scale; }
    double window_y(double gy) const { return y + gy * scale_y; }
};
} // namespace ijh::app
