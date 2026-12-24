#include "formats/level.h"
#include <algorithm>
#include <format>

namespace ijh::formats {
namespace {
// The numbers of both tables are stored in compiled files.
enum LevelWord { w_id, w_loadscreen, w_size, w_gravity, w_stepup, w_tiles, w_endtiles, w_areamask, w_areamaskofs, w_map, w_tilew, w_tileh,
    w_width, w_height, w_endmap, w_backdrop, w_hor, w_ver, w_endbackdrop, w_handle, w_object, w_endobject, w_script, w_cdtrack, w_red,
    w_green, w_blue, w_pointlight };
constexpr std::string_view level_words[] = {"ID", "LOADSCREEN", "SIZE", "GRAVITY", "STEPUP", "TILES", "ENDTILES", "AREAMASK", "AREAMASKOFS",
    "MAP", "TILEW", "TILEH", "WIDTH", "HEIGHT", "ENDMAP", "BACKDROP", "HOR", "VER", "ENDBACKDROP", "HANDLE", "OBJECT", "ENDOBJECT", "SCRIPT",
    "CDTRACK", "RED", "GREEN", "BLUE", "POINTLIGHT"};
enum ObjectWord { o_endhandle, o_persistent, o_script, o_eventlocal, o_eventglobal, o_xcontrol, o_ycontrol, o_shadowx, o_shadowy, o_action,
    o_raction, o_saction, o_endaction, o_dbranch, o_branch, o_init, o_handle, o_endobject, o_x, o_y, o_z, o_dir, o_frame, o_destaction,
    o_pbmagnet, o_red, o_green, o_blue };
constexpr std::string_view object_words[] = {"ENDHANDLE", "PERSISTENT", "SCRIPT", "EVENTLOCAL", "EVENTGLOBAL", "XCONTROL", "YCONTROL",
    "SHADOWX", "SHADOWY", "ACTION", "RACTION", "SACTION", "ENDACTION", "DBRANCH", "BRANCH", "INIT", "HANDLE", "ENDOBJECT", "X", "Y", "Z",
    "DIR", "FRAME", "DESTACTION", "PBMAGNET", "RED", "GREEN", "BLUE"};

class Parser {
public:
    explicit Parser(TokenSource& in) : in_(in) {}
    Level run() {
        for (int word; (word = in_.keyword(level_words)) != TokenSource::end;) statement(word);
        return std::move(level_);
    }

private:
    void unexpected(std::string_view word) { in_.fail("unexpected " + std::string(word)); }

    void statement(int word) {
        switch (word) {
        case w_id: level_.id = in_.integer(); break;
        case w_loadscreen:
            level_.loading_picture = in_.string();
            level_.loading_bar_x = in_.optional_integer();
            if (level_.loading_bar_x) level_.loading_bar_y = in_.optional_integer();
            break;
        case w_gravity: level_.gravity = in_.real(); break;
        case w_stepup: level_.step_up = in_.integer(); break;
        case w_tiles: tiles(); break;
        case w_areamask: level_.area_masks.push_back({in_.string()}); break;
        case w_areamaskofs: {
            AreaMaskRef ref{in_.string()};
            ref.offset_x = in_.integer();
            ref.offset_y = in_.integer();
            level_.area_masks.push_back(std::move(ref));
            break;
        }
        case w_map: map(); break;
        case w_handle: handle(); break;
        case w_object: object(); break;
        case w_script: level_.script = in_.string(); break;
        case w_cdtrack: level_.cd_track = in_.integer(); break;
        case w_red: level_.ambient_red = in_.real(); break;
        case w_green: level_.ambient_green = in_.real(); break;
        case w_blue: level_.ambient_blue = in_.real(); break;
        case w_pointlight: {
            PointLight light;
            light.index = in_.integer();
            light.x = in_.integer();
            light.y = in_.integer();
            light.z = in_.integer();
            light.red = in_.real();
            light.green = in_.real();
            light.blue = in_.real();
            light.range = in_.integer();
            level_.lights.push_back(light);
            break;
        }
        // The program knows these words but does nothing with them; every level file has an empty BACKDROP block.
        case w_size: case w_backdrop: case w_hor: case w_ver: case w_endbackdrop: break;
        default: unexpected(level_words[word]);
        }
    }

    void tiles() {
        in_.integer(); // always 0
        const int count = in_.integer();
        for (int i = 0; i < count && in_.ok(); ++i) level_.tiles.push_back(in_.tile_name());
        if (in_.ok() && in_.keyword(level_words) != w_endtiles) in_.fail("ENDTILES is missing");
    }

    void map() {
        LevelMap map;
        map.id = in_.integer();
        for (int word; (word = in_.keyword(level_words)) != w_map;) {
            if (!in_.ok()) return;
            switch (word) {
            case w_tilew: map.tile_width = in_.integer(); break;
            case w_tileh: map.tile_height = in_.integer(); break;
            case w_width: map.width = in_.integer(); break;
            case w_height: map.height = in_.integer(); break;
            case TokenSource::end: in_.fail("the map has no end"); return;
            default: unexpected(level_words[word]); return;
            }
        }
        const auto usable = [](int value) { return value > 0 && value <= 0x7fff; };
        if (!usable(map.tile_width) || !usable(map.tile_height) || !usable(map.width) || !usable(map.height)) {
            in_.fail("bad map size");
            return;
        }
        for (int y = 0; y < map.height; ++y) { // each row starts with the word MAP
            if (y && in_.keyword(level_words) != w_map) { in_.fail("a map row is missing"); return; }
            for (int x = 0; x < map.width; ++x) {
                const int cell = in_.integer();
                if (!in_.ok()) return;
                if (cell < 0 || static_cast<size_t>(cell) > level_.tiles.size()) { in_.fail(std::format("map uses tile {}", cell)); return; }
                map.cells.push_back(static_cast<uint16_t>(cell));
            }
        }
        if (in_.keyword(level_words) != w_endmap) { in_.fail("ENDMAP is missing"); return; }
        level_.maps.push_back(std::move(map));
    }

    InitValue init() {
        const int variable = in_.integer();
        return {variable, in_.integer()};
    }

    void action(ObjectHandle& handle, int word) {
        Action action;
        action.id = in_.integer();
        if (word == o_action) action.sprite = in_.string();
        else action.source = in_.integer();
        if (word == o_raction) action.kind = Action::Kind::reversed;
        if (word == o_saction) {
            action.kind = Action::Kind::part;
            action.first_frame = in_.integer();
            action.count = in_.integer();
        }
        for (;;) {
            const int next = in_.keyword(object_words);
            if (!in_.ok()) return;
            if (next == o_endaction) break;
            if (next != o_dbranch && next != o_branch) { in_.fail("ENDACTION is missing"); return; }
            Branch branch;
            branch.is_default = next == o_dbranch;
            for (int* value : {&branch.direction, &branch.frame, &branch.to_action, &branch.to_direction, &branch.to_frame}) *value = in_.integer();
            action.branches.push_back(branch);
        }
        handle.actions.push_back(std::move(action));
    }

    void handle() {
        ObjectHandle handle;
        handle.id = in_.integer();
        for (;;) {
            const int word = in_.keyword(object_words);
            if (!in_.ok()) return;
            switch (word) {
            case o_endhandle: level_.handles.push_back(std::move(handle)); return;
            case o_persistent: handle.persistent = in_.boolean(); break;
            case o_script: handle.script = in_.string(); break;
            case o_eventlocal:
            case o_eventglobal: {
                const int event = in_.integer();
                handle.events.push_back({event, in_.integer(), word == o_eventglobal});
                break;
            }
            case o_xcontrol: case o_ycontrol: in_.integer(); break; // read and ignored by the program
            case o_shadowx: handle.shadow_x = in_.integer(); break;
            case o_shadowy: handle.shadow_y = in_.integer(); break;
            case o_action: case o_raction: case o_saction: action(handle, word); break;
            case o_init: handle.init.push_back(init()); break;
            case TokenSource::end: in_.fail("ENDHANDLE is missing"); return;
            default: unexpected(object_words[word]); return;
            }
        }
    }

    void object() {
        Placement object;
        object.index = in_.optional_integer();
        if (in_.keyword(object_words) != o_handle) { in_.fail("OBJECT without HANDLE"); return; }
        object.handle = in_.integer();
        for (;;) {
            const int word = in_.keyword(object_words);
            if (!in_.ok()) return;
            switch (word) {
            case o_endobject: level_.objects.push_back(std::move(object)); return;
            case o_x: object.x = in_.integer(); break;
            case o_y: object.y = in_.integer(); break;
            case o_z: object.z = in_.integer(); break;
            case o_dir: object.direction = in_.integer(); break;
            case o_action: object.action = in_.integer(); break;
            case o_frame: object.frame = in_.real(); break;
            case o_destaction: object.target_action = in_.integer(); break;
            case o_pbmagnet: object.magnet = in_.integer(); break;
            case o_red: object.red = in_.real(); break;
            case o_green: object.green = in_.real(); break;
            case o_blue: object.blue = in_.real(); break;
            case o_init: object.init.push_back(init()); break;
            case TokenSource::end: in_.fail("ENDOBJECT is missing"); return;
            default: unexpected(object_words[word]); return;
            }
        }
    }

    TokenSource& in_;
    Level level_;
};
} // namespace

const LevelMap* Level::map(int wanted) const {
    const auto found = std::ranges::find(maps, wanted, &LevelMap::id);
    return found == maps.end() ? nullptr : &*found;
}
const ObjectHandle* Level::handle(int wanted) const {
    const auto found = std::ranges::find(handles, wanted, &ObjectHandle::id);
    return found == handles.end() ? nullptr : &*found;
}

std::optional<Level> parse_level(Bytes data, std::string& error, IncludeLoader include) {
    const auto source = is_binary_tokens(data) ? binary_tokens(data)
                                               : text_tokens(std::string(ByteReader::text(data)), "level", std::move(include));
    Level level = Parser(*source).run();
    if (!source->ok()) { error = source->error(); return std::nullopt; }
    return level;
}

std::vector<MapEdge> map_edges(const LevelMap& map) {
    std::vector<MapEdge> edges;
    // Walks along `length` cells of `lines` rows or columns; the two sides of a line are collected in one pass.
    const auto walk = [&](int lines, int length, int step, int thickness, MapEdge::Side before_side, MapEdge::Side after_side, auto&& filled) {
        for (int line = 0; line < lines; ++line) {
            int before = -1, after = -1; // open edges
            for (int i = 0; i <= length; ++i) {
                const auto update = [&](int& open, MapEdge::Side side, int neighbour, int at) {
                    const bool edge = i < length && filled(line, i) && (neighbour < 0 || neighbour >= lines || !filled(neighbour, i));
                    if (edge && open < 0) {
                        open = static_cast<int>(edges.size());
                        edges.push_back({side, i * step, 0, at});
                    } else if (!edge && open >= 0) {
                        edges[static_cast<size_t>(open)].to = i * step;
                        open = -1;
                    }
                };
                update(before, before_side, line - 1, line * thickness);
                update(after, after_side, line + 1, (line + 1) * thickness);
            }
        }
    };
    walk(map.height, map.width, map.tile_width, map.tile_height, MapEdge::Side::top, MapEdge::Side::bottom,
         [&](int y, int x) { return map.cell(x, y) != 0; });
    walk(map.width, map.height, map.tile_height, map.tile_width, MapEdge::Side::left, MapEdge::Side::right,
         [&](int x, int y) { return map.cell(x, y) != 0; });
    return edges;
}
} // namespace ijh::formats
