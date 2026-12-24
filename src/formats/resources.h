#pragma once
#include "formats/area.h"
#include "formats/font.h"
#include "formats/game_files.h"
#include "formats/level.h"
#include "formats/script.h"
#include "formats/sprite.h"

namespace ijh::formats {
enum class ResourceType : uint8_t { archive, picture, sprite, sprite_picture, script, level, areas, level_size, script_text, text, font, saved_game,
    level_state, sound, movie, program, other };
constexpr int resource_type_count = 17;
std::string_view type_name(ResourceType);
std::string_view type_description(ResourceType);

struct Resource {
    std::string path;    // as levels and scripts name it, with the spelling of the archive
    ResourceType type = ResourceType::other;
    uint64_t size = 0;
    int archive = -1;    // index into GameFiles::archives(), -1: loose file
};
std::vector<Resource> list_resources(const GameFiles&); // sorted by path, any case
ResourceType resource_type(std::string_view path);
// Parses the resource and everything inside of it. Gives an error text, or nothing if all is well. Types without a parser of
// their own (sounds, movies, programs) are only checked for their signature.
// `notes` gets oddities that the program copes with.
std::optional<std::string> check_resource(const GameFiles&, const Resource&, std::vector<std::string>& notes);

// All loaders take a path as it stands in a level or script, and use the compiled form of texts first, like the original.
std::optional<ScriptModule> load_script(const GameFiles&, std::string_view path, std::string& error);
// The names that the game's own text files define for variables, events and global procedures.
ScriptNames load_script_names(const GameFiles&);
std::optional<Sprite> load_sprite(const GameFiles&, std::string_view path, std::string& error); // valid as long as the GameFiles
std::optional<Tga> load_picture(const GameFiles&, std::string_view path, std::string& error);

struct LevelExit { std::string level; int procedure = 0, line = 0; }; // level: normalised path
struct LevelData {
    std::string path; // normalised, for example levels\1beach\beach\level.txt
    Level level;
    std::vector<Area> areas; // of all area files, moved to their place
    std::vector<PathPoint> paths;
    std::vector<LevelExit> exits; // from the scripts of the level
};
std::vector<std::string> find_levels(const GameFiles&); // paths of all levels
std::optional<LevelData> load_level(const GameFiles&, std::string_view path, std::string& error);

// The animation that an object of the level shows: follows reversed and partial actions to the file.
struct ActionFrames { std::string sprite; int first = 0, count = -1; bool reversed = false; };
std::optional<ActionFrames> resolve_action(const ObjectHandle&, int action);

// Map 0 with all its tiles. Tiles that are missing or damaged stay black and are named in `problems`.
Image compose_map(const GameFiles&, const Level&, std::vector<std::string>& problems);
} // namespace ijh::formats
