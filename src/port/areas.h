#pragma once
// The solid parts of a level, its lamps and the areas with a light of their own. Scripts create, copy, turn and remove them.
#include <optional>
#include <span>
#include "port/data.h"

namespace ijh::port {
#pragma pack(push, 1)
struct Lamp { uint32_t used; uint16_t x, y, z; uint8_t color[3]; uint16_t range; };
#pragma pack(pop)
static_assert(sizeof(Lamp) == 15);
inline Lamp& lamp(int n) { return ref<Lamp>(0x47c6f8 + addr(n) * addr(sizeof(Lamp))); }                     // 32
inline Area& light_area(int n) { return ref<Area>(0x469570 + addr(n) * addr(sizeof(Area))); }               // 50; its mask is a color

struct Color { uint8_t red, green, blue; };

void measure(Area&);                      // everything that follows from the corners
// Each returns the number of the new one, or nothing if all places are taken.
std::optional<int> add_area(int16_t bottom, int16_t top, std::span<const Corner>);
std::optional<int> add_light_area(int16_t bottom, int16_t top, std::span<const Corner>, Color);
std::optional<int> add_lamp(uint16_t x, uint16_t y, uint16_t z, Color, uint16_t range);
std::optional<int> add_copy(const Area&);
void copy_area(Area& to, const Area& from);
void remove_area(uint16_t number);        // and no object stands on it or beside it any more
void turn_area(Area&, int16_t x, int16_t y, double angle);        // around a point
} // namespace ijh::port
