#pragma once
#include "formats/area.h"
#include "formats/level.h"

namespace ijh::formats {
// The state of a level while it is played. The program writes it when the hero leaves a level (nnnnn.LVL, nnnnn is the level's id)
// and at the end of a saved game. The files have no version; the only check value is the marker in front of the objects.
struct SavedObject {
    struct Position { int x = 0, y = 0, z = 0; };
    int index = 0, handle = 0, action = 0, direction = 0;
    double x = 0, y = 0, z = 0, velocity_x = 0, velocity_y = 0, velocity_z = 0, frame = 0;
    int radius = 0, height = 0;
    std::array<int16_t, 100> locals{}; // L0 to L99
    std::vector<Position> route;       // where it is walking to
};
struct SavedArea { int index = 0; bool enabled = false; Area area; };
struct SavedResource { int slot = 0; std::string path; };
struct LevelState {
    int level_id = 0;
    double gravity = 0;
    int step_up = 0;
    std::vector<LevelMap> maps;
    std::vector<std::vector<MapEdge>> edges; // one list per map
    int cd_track = 0;
    uint8_t ambient_red = 0, ambient_green = 0, ambient_blue = 0;
    int view_x = 0, view_y = 0; // left upper corner of the picture on the map
    std::vector<int> focus;     // objects that the view follows, -1: empty slot
    std::vector<SavedObject> objects;
    std::vector<SavedArea> areas, area_lights;
    std::vector<PointLight> lights;
    std::vector<PathPoint> paths;
    std::array<int16_t, 500> globals{}; // G0 to G499
    std::vector<SavedResource> pictures, sounds;

    const SavedObject* hero() const; // the object of handle 0
};
std::optional<LevelState> parse_level_state(Bytes, std::string& error);

struct SavedGame {
    std::string name;       // given by the player, at most 80 characters
    Image thumbnail;        // 80x80
    std::string level_path; // for example LEVELS\1BEACH\BEACH\LEVEL.TXT
    LevelState state;
};
constexpr int thumbnail_side = 80;
// Only the part that a list of saved games shows.
struct SavedGameHeader { std::string name, level_path; Image thumbnail; int level_id = 0; };
std::optional<SavedGameHeader> parse_saved_game_header(Bytes, std::string& error);
std::optional<SavedGame> parse_saved_game(Bytes, std::string& error);
} // namespace ijh::formats
