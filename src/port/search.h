#pragma once
// What the objects find out about the level: distances, what they see and touch, whom they aim at, and ways to walk.
#include <cstdint>
#include <optional>
#include <span>
#include "port/data.h"

namespace ijh::port {
struct Point { int x, y, z; };

int flat_distance(int x0, int y0, int x1, int y1);        // roughly, without a root
bool is_at(const Object&, Point);                         // whether the point is within the object
Object* object_at(Point);
bool touches(const Object&, const Area&);
bool sees(Point from, int x, int y);                      // no solid area between them at the height of `from`
// The nearest within a strip along the line. The original does not store the distance of the first one that it finds; `first_distance`
// stands for what it has instead. Without it the real distance counts.
Object* target_ahead(Point from, int x, int y, std::optional<uint32_t> first_distance = {});
// The one that draws shots most strongly, or else the nearest, in a cone of so many degrees around the direction to x, y.
Object* target_in_cone(Point from, int x, int y, int degrees, int height);
struct Walker { uint16_t height, climb, drop; };          // how much it steps up and falls down on its way
bool can_walk(Walker, Point from, Point to);              // straight on
// Over the way points of the level. Returns how many points of the way were written; 0: there is none.
int find_path(const Object&, Point to, std::span<Object::WayPoint> way);
} // namespace ijh::port
