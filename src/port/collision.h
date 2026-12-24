#pragma once
#include "port/data.h"

namespace ijh::port {
constexpr int kMostContacts = 2;          // of an object in one step; after that it stops

// Whether a point lies in the outline of an area. Points on its lower and right sides do not.
bool inside(const Area&, int16_t x, int16_t y);
// Both look for a contact in this step that comes before the one found so far.
void touch_object(Object&, Object&, Contact& found);      // two upright cylinders
void touch_area(Area&, Object&, Contact& found);
} // namespace ijh::port
