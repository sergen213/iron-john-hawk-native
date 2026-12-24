#pragma once
// The picture of a level, in the order in which a step of the game calls it. The listener (listener.h) hears of everything.
#include "port/data.h"

namespace ijh::port {
void draw_level_map(int camera_x, int camera_y, const Map&);
void draw_level_objects();
void paint_picture();                     // the finished lines onto the screen
void empty_picture();                     // for the next one
} // namespace ijh::port
