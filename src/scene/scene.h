#pragma once
// What the program draws in one picture of a level: map tiles, sprites back to front, and the display on top.
// Captured on the guest thread from the calls to its blitter (0x430960), consumed by the enhanced presentation.
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ijh::scene {
enum class Mix : uint8_t { Opaque, Half /* mean of both */, Add, Shadow /* halves what is below */ };

// The decoded pixels of a surface; shared by all pictures that use them.
struct Image {
    uint64_t key = 0;                    // of the contents, stable between runs
    int w = 0, h = 0;
    std::vector<uint32_t> rgba;          // straight alpha, 0 or 255; shadows are black
    bool shadow = false;
    bool five_bits = false;              // came from RGB555; the program leaves the lowest green bit of RGB565 clear
    bool scenery = false;                // a cut-out of the map: transparent pixels hold the colours of the map around it
};
using ImagePtr = std::shared_ptr<const Image>;

struct Sprite {
    ImagePtr image;
    int x = 0, y = 0;                    // left top corner on the screen
    bool mirrored = false;
    Mix mix = Mix::Opaque;
    std::array<uint8_t, 3> light{255, 255, 255}; // the program's own shading of the object
    int object = -1;                     // slot of the object it belongs to; -1: tile or unknown
    uint32_t serial = 0;                 // tells two users of one slot apart
    int age = 0;                         // pictures since the object appeared
    int foot_x = 0, foot_y = 0;          // where the object stands, on the screen
    int anchor_x = 0, anchor_y = 0;      // where the program puts the picture's origin; for shadows on the floor
    int part = 0;                        // counts the sprites of one object in one picture
    int scan_row = -1;                   // row drawn without red (teleport effect)
    int owner = -1;                      // scenery: index of the sprite it covers
    int tile_x = -1, tile_y = -1;        // tiles: position in the map
    // Scenery painted over the sprite before it: only this part, which is that sprite's rectangle. w 0: everything.
    int clip_x = 0, clip_y = 0, clip_w = 0, clip_h = 0;
};
struct Light { int slot = 0; bool passing = false; /* made by a script: a shot, a fire; the level's own lights are painted into the map */ int x = 0, y = 0, z = 0; std::array<uint8_t, 3> rgb{}; int range = 0; }; // screen coordinates

struct Overlay {                         // what the scripts drew after the world: health, ammunition, texts
    int x = 0, y = 0, w = 0, h = 0;
    std::vector<uint32_t> rgba;
};
struct Scene {
    int width = 0, height = 0;           // of the picture
    int camera_x = 0, camera_y = 0;      // map position of its left top corner
    int map_w = 0, map_h = 0;            // size of the map in pixels
    int tile_w = 0, tile_h = 0;
    uint32_t level = 0;                  // the program's number of level and map, for detecting changes
    uint64_t tick = 0;                   // game clock when the picture was begun
    int64_t time = 0;                    // the same in CLOCK_MONOTONIC nanoseconds
    std::vector<Sprite> tiles, sprites;
    std::vector<Light> lights;
    std::array<uint8_t, 3> ambient{255, 255, 255};
    Overlay overlay;
};
using ScenePtr = std::shared_ptr<const Scene>;

void install();                          // hooks; after the module is mapped
void set_enabled(bool);                  // capturing costs a little; off for the original picture
// On the guest thread, when the program shows a picture: the scene that belongs to it, or null for menus, films and dialogs.
ScenePtr take(const uint8_t* pixels, int pitch, int width, int height);
// The program's own pointer. While scenes are captured it is not drawn into the picture: the presentation shows it, at once
// and at the rate of the monitor, where the program will have it after reading the motion that waits.
struct Pointer {
    ImagePtr image;                      // null: there is none
    int x = 0, y = 0;                    // of the image's left top corner, from the pointer's place
    bool operator==(const Pointer&) const = default;
};
Pointer take_pointer();                  // guest thread, when the program shows a picture
struct Place { double x = 0, y = 0; bool operator==(const Place&) const = default; };
Place pointer_place(double rest_x, double rest_y); // any thread, in game pixels; `rest`: motion below one pixel, not yet passed on
struct Check { uint64_t pictures = 0, exact = 0; uint64_t worst = 0; };  // software replay against the program's own pixels
void set_check(bool);
Check check();
} // namespace ijh::scene
