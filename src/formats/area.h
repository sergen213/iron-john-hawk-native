#pragma once
#include "formats/bytes.h"
#include <optional>
#include <vector>

namespace ijh::formats {
// Positions of a level are x and y on the floor and z upwards. A point is drawn at (x, y - z) on the level's map.
struct Point { int x = 0, y = 0; };

// A vertical prism: the polygon `points` (at most 30) from z = bottom to z = top.
struct Area {
    enum class Kind : uint8_t {
        solid,   // blocks movement, can be stood on, hides what is behind it if it has a mask
        trigger, // only noticed by scripts
        light,   // replaces the ambient colour for objects inside
    };
    Kind kind = Kind::solid;
    int id = 0;                                   // for scripts, 0: none. Solid areas can have one too
    int left = 0, top_y = 0, right = 0, bottom_y = 0; // bounds of the polygon
    int bottom = 0, top = 0;
    std::vector<Point> points;
    uint8_t red = 255, green = 255, blue = 255;   // light only

    // The part of the map picture that shows this area. The program draws these map pixels again over objects behind it.
    struct Mask {
        int kind = 0; // 0: no mask; 1 and rarely 2, which the program treats alike
        int left = 0, top = 0, right = 0, bottom = 0; // on the map, right and bottom are exclusive
        std::vector<uint16_t> rows;                     // where the runs of each row start; one row more than is used
        std::vector<uint8_t> runs;                      // lengths: shown, hidden, shown ... The first is often 0
    } mask;
};

struct MaskRun { int x, y, count; };
// The shown runs of the mask: the map pixels that are drawn again over objects behind the area.
// False if the data is damaged.
bool decode_mask(const Area::Mask&, std::vector<MaskRun>& runs);

// Way points for walking characters; links are indices of other points.
struct PathPoint { int x = 0, y = 0, z = 0; std::vector<uint16_t> links; };

struct AreaFile {
    std::vector<Area> areas;
    std::vector<PathPoint> paths;
};
std::optional<AreaFile> parse_arm(Bytes, std::string& error);
// What AREAMASKOFS does: moves the areas and their masks. The program leaves the path points where they are.
void move_areas(AreaFile&, int dx, int dy);
} // namespace ijh::formats
