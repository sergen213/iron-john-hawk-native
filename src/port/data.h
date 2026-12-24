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
    struct Action {                       // what happens while the picture is shown
        enum Kind : uint8_t { None, Picture, Sound, Body, Event };
        Kind kind;
        int16_t values[8];                // Picture: flags (2: mirrored), place x and y, number; Sound: [2] number; Body: radius, height; Event: event and its parameters
    };
    struct Branch { uint8_t animation; int8_t direction, frame; };        // frame -1: there is none
    int16_t move[3];                      // what the object moves by itself while it is shown
    Action actions[8];
    Branch branches[16];                  // from here to other animations; the first one is the normal way
};
struct Animation {                        // 0x80 bytes
    uint8_t unknown_00[0xc];
    guest::Ptr<const Frame> frames[8];    // one list per direction
    uint8_t unknown_2c[0x50];
    guest::Ptr<const uint16_t> palette;   // 256 colours of 5 bits each
};
struct ObjectClass {                      // 0x29d bytes
    guest::Ptr<const Animation> animations;
    uint8_t unknown_04[0x289];
    int16_t shadow_x, shadow_y;           // 0x28d
    uint8_t unknown_291[0xc];
};
struct Object {                           // 0x43c bytes
    struct EventHandler {                 // what it does when something happens
        enum Source : uint8_t { None, GlobalModule, OwnModule };
        Source source;                    // where the procedure is
        uint32_t procedure;
    };
    struct WayPoint { uint16_t x, y, z; };
    uint32_t used;
    uint32_t removed;                     // goes away in the next step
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
    uint32_t paused;                      // 0x6c: the animation stands still
    uint16_t animation;                   // 0x70
    int8_t direction;                     // 0x72
    double frame;                         // 0x73
    int8_t wanted_animation;              // 0x7b: branches lead to it; -1: none
    uint8_t unknown_7c[4];
    uint32_t module;                      // 0x80: with its own procedures
    EventHandler events[16];              // 0x84
    int16_t locals[100];                  // 0xd4: the script variables L0 to L99
    guest::Ptr<Object> target;            // 0x19c: which its script deals with
    WayPoint path[16];                    // 0x1a0: from here to where it wants to go
    uint16_t path_length;                 // 0x200
    uint8_t own_light[3];                 // 0x202: that it gives off itself
    uint8_t light_scale[3];               // 0x205
    uint8_t light[3];                     // 0x208: red, green, blue that fall on it
    uint16_t lit_palette[256];            // 0x20b
    uint32_t has_mask;                    // 0x40b: only this area may hide it
    uint16_t mask_area;
    uint32_t has_shadow_area;             // 0x411
    uint32_t shadow_disabled;             // 0x415
    uint16_t shadow_area;
    int8_t alpha;                         // 0x41b
    uint16_t magnet;                      // 0x41c: how strongly shots are drawn to it
    uint8_t effects[0x10];                // 0x41e: how it is drawn (Effects in blit.h), up to and including the next 5 values
    uint32_t draws_blue;                  // 0x42e
    uint16_t blue_offset;
    int16_t x_offset, y_offset;           // 0x434
    uint8_t unknown_438[4];
};
struct Corner { int16_t x, y; };
struct Area {                             // a solid part of the level, or one that triggers something; 0x2c4 bytes
    uint32_t used, solid, only_some;
    uint16_t id;                          // for scripts; 0: none
    int16_t x0, y0, x1, y1;               // 0x0e: around its corners
    int16_t bottom, top;                  // 0x16
    uint8_t corner_count;                 // 0x1a
    Corner corners[30];                   // 0x1b
    double slopes[30];                    // 0x93: of the side that begins at the corner, y per x
    double angles[30];                    // 0x183: its direction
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
static_assert(offsetof(Object, events) == 0x84 && offsetof(Object, locals) == 0xd4 && offsetof(Object, target) == 0x19c && offsetof(Object, path_length) == 0x200);
static_assert(offsetof(Object, has_mask) == 0x40b && offsetof(Object, alpha) == 0x41b && offsetof(Object, draws_blue) == 0x42e && offsetof(ObjectClass, shadow_x) == 0x28d);

inline ObjectClass& object_class(uint16_t n) { return ref<ObjectClass>(0x471fc4 + n * addr(sizeof(ObjectClass))); }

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
// The width that scripts and sounds see. With a wider picture they still see 640 pixels, except while they draw the display, so that
// the game goes the same way with every width (src/game/view.cpp).
inline int g_game_width = 0;              // 0: that of the view
inline int game_width() { return g_game_width ? g_game_width : view().width; }
inline int followed_count() { return ref<uint16_t>(0x51246e); }
inline const Object* followed_object(int n) { return ptr<const Object>(ref<addr>(0x512458 + addr(n) * 4)); }

// Where red, green and blue begin in a pixel of the screen.
struct PixelFormat { int red, green, blue; };
inline PixelFormat screen_format() { return {ref<int32_t>(0x512ab0), ref<int32_t>(0x512aa8), ref<int32_t>(0x512aac)}; }
} // namespace ijh::port
