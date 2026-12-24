#pragma once
#include "formats/picture.h"
#include "formats/tokens.h"
#include <vector>

namespace ijh::formats {
struct LevelMap {
    int id = 0;
    int tile_width = 0, tile_height = 0;
    int width = 0, height = 0;    // in tiles
    std::vector<uint16_t> cells;  // rows from the top; 0: black, n: entry n - 1 of Level::tiles
    int cell(int x, int y) const { return cells[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)]; }
    int pixel_width() const { return width * tile_width; }
    int pixel_height() const { return height * tile_height; }
};

// The outline of the used cells of a map. The program keeps the view inside of it, so these are the camera limits.
struct MapEdge {
    enum class Side : uint8_t { left = 0, right = 1, top = 2, bottom = 3 };
    Side side = Side::left;
    int from = 0, to = 0; // along the edge
    int at = 0;           // x of a left or right edge, y of the others
};
std::vector<MapEdge> map_edges(const LevelMap&); // in the order of the original

struct AreaMaskRef { std::string file; int offset_x = 0, offset_y = 0; };

// x, y, z are floor coordinates and height, see area.h.
struct PointLight {
    int index = 0;
    int x = 0, y = 0, z = 0;
    double red = 0, green = 0, blue = 0; // 0 to 1
    int range = 0; // brightness falls off as range / (range + distance) and ends at 5 * range
};

// What follows a frame of an animation, if it is not simply the next frame. Direction -1: every one; negative frames count from the end.
struct Branch {
    bool is_default = false; // always taken; the others only if a script has asked for the animation `to_action`
    int direction = 0, frame = 0;
    int to_action = 0, to_direction = 0, to_frame = 0;
};
struct Action {
    enum class Kind : uint8_t { file, reversed, part };
    Kind kind = Kind::file;
    int id = 0;
    std::string sprite;              // file
    int source = 0;                  // reversed, part: action it is taken from
    int first_frame = 0, count = -1; // part; -1: all frames
    std::vector<Branch> branches;
};
struct EventHandler { int event = 0, procedure = 0; bool global = false; }; // global: procedure of the level's global script
struct InitValue { int variable = 0, value = 0; };                          // variable numbers: see script.h

// A type of object: its script and animations.
struct ObjectHandle {
    int id = 0;
    bool persistent = false; // stays loaded when the level changes
    std::string script;
    std::vector<EventHandler> events;
    int shadow_x = 0, shadow_y = 0;
    std::vector<Action> actions;
    std::vector<InitValue> init;
};

struct Placement {
    std::optional<int> index; // fixed object number, otherwise the next free one
    int handle = 0;
    int x = 0, y = 0, z = 0;
    int direction = 0, action = 0;
    double frame = 0;
    std::optional<int> target_action;
    int magnet = 5;
    double red = 0, green = 0, blue = 0; // light of its own
    std::vector<InitValue> init;
};

struct Level {
    std::optional<int> id;
    std::string loading_picture;
    std::optional<int> loading_bar_x, loading_bar_y;
    double gravity = 2;
    int step_up = 25;
    std::vector<std::string> tiles;
    std::vector<LevelMap> maps; // the program draws map 0 and collides with its areas; the others are never used by the known levels
    std::vector<AreaMaskRef> area_masks;
    std::string script; // the global script
    std::vector<ObjectHandle> handles;
    std::vector<Placement> objects;
    std::vector<PointLight> lights;
    std::optional<int> cd_track;
    double ambient_red = 1, ambient_green = 1, ambient_blue = 1;

    const LevelMap* map(int id) const;
    const ObjectHandle* handle(int id) const;
};
// Text or compiled form.
std::optional<Level> parse_level(Bytes, std::string& error, IncludeLoader = {});
} // namespace ijh::formats
