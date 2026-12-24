#pragma once
// The program's data as far as rewritten functions use it. As long as original code runs, it lies at the original's places.
#include <cstdint>
#include "runtime/guest.h"

namespace ijh::port {
using guest::addr;
using guest::ptr;
using guest::ref;

#pragma pack(push, 1)
struct Animation {                        // one per direction of movement and action; 0x80 bytes
    uint8_t unknown[0x7c];
    guest::Ptr<const uint16_t> palette;   // 256 colours of 5 bits each
};
struct ObjectClass {                      // 0x29d bytes
    guest::Ptr<const Animation> animations;
    uint8_t unknown[0x299];
};
struct Object {                           // 0x43c bytes
    uint32_t used;
    uint8_t unknown_04[8];
    double x, y, z;                       // on the map; z is the height above the floor
    uint8_t unknown_24[0x46];
    uint16_t object_class;                // 0x6a
    uint8_t unknown_6c[4];
    uint16_t animation;                   // 0x70
    uint8_t unknown_72[0x196];
    uint8_t light[3];                     // 0x208: red, green, blue that fall on it
    uint16_t lit_palette[256];            // 0x20b
    uint8_t unknown_40b[0x31];
};
struct Barrier {                          // a line that the view keeps away from; 13 bytes
    enum Side : uint8_t { Left, Right, Top, Bottom };
    Side side;                            // where the line lies as seen from the view
    int32_t from, to, at;                 // its ends, and its place across
};
struct Map {
    uint32_t used;
    uint16_t tile_w, tile_h, columns, rows;
    addr cells;
    Barrier barriers[32];                 // 0x10
    uint16_t barrier_count;               // 0x1b0
};
#pragma pack(pop)
static_assert(sizeof(Barrier) == 13 && offsetof(Map, barriers) == 0x10 && offsetof(Map, barrier_count) == 0x1b0);
static_assert(sizeof(Animation) == 0x80 && sizeof(ObjectClass) == 0x29d && sizeof(Object) == 0x43c);
static_assert(offsetof(Object, object_class) == 0x6a && offsetof(Object, animation) == 0x70 && offsetof(Object, light) == 0x208 && offsetof(Object, lit_palette) == 0x20b);

inline const ObjectClass& object_class(uint16_t n) { return ref<ObjectClass>(0x471fc4 + n * addr(sizeof(ObjectClass))); }

inline const Map& map() { return ref<Map>(0x50ed20); }
inline int32_t& camera_x() { return ref<int32_t>(0x512428); }     // left top corner of the view on the map
inline int32_t& camera_y() { return ref<int32_t>(0x512424); }
struct View { int width, height, focus_x, focus_y; };             // focus: where in the view the followed place is kept
inline View view() { return {ref<int32_t>(0x447050), ref<int32_t>(0x447054), ref<int32_t>(0x5123ec), ref<int32_t>(0x5123f4)}; }
inline int followed_count() { return ref<uint16_t>(0x51246e); }
inline const Object* followed_object(int n) { return ptr<const Object>(ref<addr>(0x512458 + addr(n) * 4)); }

// Where red, green and blue begin in a pixel of the screen.
struct PixelFormat { int red, green, blue; };
inline PixelFormat screen_format() { return {ref<int32_t>(0x512ab0), ref<int32_t>(0x512aa8), ref<int32_t>(0x512aac)}; }
} // namespace ijh::port
