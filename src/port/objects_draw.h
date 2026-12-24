#pragma once
// Draws the objects of the level: which are to be seen, how much light they get, and in which order they cover each other.
#include "port/blit.h"
#include "port/data.h"

namespace ijh::port {
struct Painter {                          // where the images and the pieces of the map in front of them go
    void (*image)(int x, int y, const resource::Surface&, const Effects&);
    void (*map)(Mask&, int x0, int y0, int x1, int y1);
};
void draw_objects(const Painter&);
bool on_screen(const Object&);            // whether a part of its picture or its shadow may be seen
bool in_front(const Area&, int x, int y); // whether its lower edge is below a point, so that it hides what stands there
void draw_map_in_front(const Painter&, int x, int y, int z, int x0, int y0, int w, int h);
uint32_t rough_distance(int x, int y, int z);
} // namespace ijh::port
