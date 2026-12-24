#pragma once
// The program's data as far as rewritten functions use it. As long as original code runs, it lies at the original's places.
#include <cstdint>
#include "runtime/guest.h"

namespace ijh::port {
using guest::addr;
using guest::ptr;
using guest::ref;

#pragma pack(push, 1)
struct Frame {                            // one picture of an animation; 0xbe bytes
    int16_t move[3];                      // what the object moves by itself while it is shown
    uint8_t unknown[0xb8];
};
struct Animation {                        // 0x80 bytes
    uint8_t unknown_00[0xc];
    guest::Ptr<const Frame> frames[8];    // one list per direction
    uint8_t unknown_2c[0x50];
    guest::Ptr<const uint16_t> palette;   // 256 colours of 5 bits each
};
struct ObjectClass {                      // 0x29d bytes
    guest::Ptr<const Animation> animations;
    uint8_t unknown[0x299];
};
struct Object {                           // 0x43c bytes
    uint32_t used;
    uint8_t unknown_04[4];
    uint32_t meets_some;                  // 0x08: also the areas that are only there for some
    double x, y, z;                       // on the map; z is the height above the floor
    double velocity[3];                   // 0x24: per step, without the movement of the animation
    double step[3];                       // 0x3c: the way it goes in this step
    uint16_t contacts;                    // 0x54: in this step
    uint32_t still;                       // 0x56
    uint16_t radius, height;              // 0x5a
    uint8_t unknown_5e[4];
    int16_t wall, floor, touched, unknown_68; // 0x62: area beside it, area below it and object it ran into; -1: none
    uint16_t object_class;                // 0x6a
    uint8_t unknown_6c[4];
    uint16_t animation;                   // 0x70
    int8_t direction;                     // 0x72
    double frame;                         // 0x73
    uint8_t unknown_7b[0x18d];
    uint8_t light[3];                     // 0x208: red, green, blue that fall on it
    uint16_t lit_palette[256];            // 0x20b
    uint8_t unknown_40b[0x31];
};
struct Corner { int16_t x, y; };
struct Area {                             // a solid part of the level, or one that triggers something; 0x2c4 bytes
    uint32_t used, solid, only_some;
    uint8_t unknown_0c[2];
    int16_t x0, y0, x1, y1;               // 0x0e: around its corners
    int16_t bottom, top;                  // 0x16
    uint8_t corner_count;                 // 0x1a
    Corner corners[30];                   // 0x1b
    double slopes[60];                    // 0x93: of the side that begins at the corner, y per x
    uint16_t lengths[30];                 // 0x273: of the sides
    uint8_t mask[0x15];                   // 0x2af
};
// What the search for the earliest collision of an object has found so far.
struct Response { double step[3], velocity[3]; int32_t on_top, slides; };  // how an object goes on afterwards
struct Contact {
    enum Kind : uint8_t { None, WithArea, WithObject };
    Kind kind;
    double time;                          // 0 now, 1 at the end of the step
    guest::Ptr<Area> area; guest::Ptr<Object> object;     // 0x09
    Response response;                                    // 0x11
    guest::Ptr<Object> first, second;                     // 0x49
    Response first_response, second_response;             // 0x51, 0x89
};
// The next collision of an object in this step; 0x71 bytes, one per object.
struct Event {
    enum Kind : uint8_t { WithArea, WithObject, None };
    Kind kind;
    double time;                          // from now
    int16_t area, other;                  // 0x09
    double velocity[3], step[3];          // 0x0d: how the object goes on
    double other_velocity[3], other_step[3];              // 0x3d
    int32_t on_top;                       // 0x6d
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
static_assert(sizeof(Area) == 0x2c4 && offsetof(Area, corners) == 0x1b && offsetof(Area, slopes) == 0x93 && offsetof(Area, lengths) == 0x273 && offsetof(Area, mask) == 0x2af);
static_assert(sizeof(Response) == 0x38 && sizeof(Contact) == 0xc1 && offsetof(Contact, first) == 0x49 && offsetof(Contact, second_response) == 0x89);
static_assert(offsetof(Object, contacts) == 0x54 && offsetof(Object, radius) == 0x5a && offsetof(Object, wall) == 0x62);
static_assert(sizeof(Frame) == 0xbe && sizeof(Event) == 0x71 && offsetof(Event, other_step) == 0x55 && offsetof(Object, frame) == 0x73);
static_assert(sizeof(Barrier) == 13 && offsetof(Map, barriers) == 0x10 && offsetof(Map, barrier_count) == 0x1b0);
static_assert(sizeof(Animation) == 0x80 && sizeof(ObjectClass) == 0x29d && sizeof(Object) == 0x43c);
static_assert(offsetof(Object, object_class) == 0x6a && offsetof(Object, animation) == 0x70 && offsetof(Object, light) == 0x208 && offsetof(Object, lit_palette) == 0x20b);

inline const ObjectClass& object_class(uint16_t n) { return ref<ObjectClass>(0x471fc4 + n * addr(sizeof(ObjectClass))); }

inline Object& object(int n) { return ref<Object>(0x47d6e8 + addr(n) * addr(sizeof(Object))); }  // 256
inline Area& area(int n) { return ref<Area>(0x4c12e8 + addr(n) * addr(sizeof(Area))); }          // 200
inline Event& event(int n) { return ref<Event>(0x4e70f0 + addr(n) * addr(sizeof(Event))); }
inline double gravity() { return ref<double>(0x4ee1f8); }
inline double& step_elapsed() { return ref<double>(0x4ee1f0); }   // how much of the present step the collisions have used up
inline int climb_height() { return ref<int16_t>(0x4ee200); }      // so much an object steps up without stopping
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
