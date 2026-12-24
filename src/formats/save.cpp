#include "formats/save.h"
#include <algorithm>
#include <bitset>
#include <format>

namespace ijh::formats {
namespace {
constexpr uint16_t object_marker = 0x4f42, list_end = 0xffff;

bool read_map(ByteReader& in, LevelState& state, std::string& error) {
    LevelMap map;
    map.id = in.get<uint16_t>();
    map.tile_width = in.get<uint16_t>();
    map.tile_height = in.get<uint16_t>();
    map.width = in.get<uint16_t>();
    map.height = in.get<uint16_t>();
    const auto edge_count = in.get<uint16_t>();
    std::vector<MapEdge> edges(edge_count <= in.left() / 13 ? edge_count : 0);
    if (edges.size() != edge_count) { error = "truncated map"; return false; }
    for (MapEdge& edge : edges) {
        const auto side = in.get<uint8_t>();
        if (side > 3) { error = "damaged map outline"; return false; }
        edge.side = static_cast<MapEdge::Side>(side);
        edge.from = in.get<int32_t>();
        edge.to = in.get<int32_t>();
        edge.at = in.get<int32_t>();
    }
    const size_t cells = static_cast<size_t>(map.width) * static_cast<size_t>(map.height);
    if (!in.ok() || cells > in.left() / 4) { error = "truncated map"; return false; }
    map.cells.reserve(cells);
    for (size_t i = 0; i < cells; ++i) map.cells.push_back(static_cast<uint16_t>(in.get<uint32_t>()));
    state.maps.push_back(std::move(map));
    state.edges.push_back(std::move(edges));
    return true;
}

SavedObject read_object(ByteReader& in) {
    SavedObject object;
    object.index = in.get<uint16_t>();
    in.take(4);
    object.x = in.get<double>();
    object.y = in.get<double>();
    object.z = in.get<double>();
    ByteReader motion(in.take(0x36));
    object.velocity_x = motion.get<double>();
    object.velocity_y = motion.get<double>();
    object.velocity_z = motion.get<double>();
    ByteReader body(in.take(0x10));
    object.radius = body.get<uint16_t>();
    object.height = body.get<uint16_t>();
    object.handle = in.get<uint16_t>();
    in.take(4);
    object.action = in.get<uint16_t>();
    object.direction = in.get<uint8_t>();
    object.frame = in.get<double>();
    in.take(1 + 4 + 4 + 0x50);
    if (const Bytes raw = in.take(sizeof object.locals); !raw.empty()) std::memcpy(object.locals.data(), raw.data(), raw.size());
    in.take(2); // object it belongs to
    const auto route = in.get<uint16_t>();
    for (int i = 0; i < route && in.ok(); ++i) {
        SavedObject::Position point;
        point.x = in.get<int16_t>();
        point.y = in.get<int16_t>();
        point.z = in.get<int16_t>();
        object.route.push_back(point);
    }
    in.take(39); // colours, shadow and drawing options
    return object;
}

bool read_areas(ByteReader& in, std::vector<SavedArea>& out, bool lights, std::string& error) {
    const auto count = in.get<uint16_t>();
    for (int i = 0; i < count && in.ok(); ++i) {
        SavedArea saved;
        Area& area = saved.area;
        saved.index = in.get<uint16_t>();
        saved.enabled = in.get<uint32_t>() != 0;
        area.id = in.get<uint16_t>();
        area.left = in.get<int16_t>();
        area.top_y = in.get<int16_t>();
        area.right = in.get<int16_t>();
        area.bottom_y = in.get<int16_t>();
        area.bottom = in.get<int16_t>();
        area.top = in.get<int16_t>();
        area.kind = in.get<uint32_t>() ? Area::Kind::trigger : Area::Kind::solid;
        const auto points = in.get<uint8_t>();
        for (int n = 0; n < points; ++n) {
            const int x = in.get<int16_t>();
            area.points.push_back({x, in.get<int16_t>()});
        }
        in.take(size_t{points} * (8 + 8 + 2)); // slope, direction and length of each side
        if (lights) {
            area.kind = Area::Kind::light;
            area.red = in.get<uint8_t>();
            area.green = in.get<uint8_t>();
            area.blue = in.get<uint8_t>();
        } else if ((area.mask.kind = in.get<uint8_t>())) {
            area.mask.left = in.get<int16_t>();
            area.mask.top = in.get<int16_t>();
            area.mask.right = in.get<int16_t>();
            area.mask.bottom = in.get<int16_t>();
            const auto runs = in.get<uint16_t>(), rows = in.get<uint16_t>();
            const Bytes row_data = in.take(size_t{rows} * 2), run_data = in.take(runs);
            area.mask.rows.resize(row_data.size() / 2);
            if (!row_data.empty()) std::memcpy(area.mask.rows.data(), row_data.data(), row_data.size());
            area.mask.runs.assign(run_data.begin(), run_data.end());
        }
        out.push_back(std::move(saved));
    }
    if (!in.ok()) error = "truncated areas";
    return in.ok();
}

// A list of the free slots; every other slot has an entry behind it. Gives the number of entries.
template <size_t N> bool free_slots(ByteReader& in, size_t& used, std::string& error) {
    std::bitset<N> seen;
    for (;;) {
        const auto slot = in.get<uint16_t>();
        if (!in.ok() || (slot != list_end && (slot >= N || seen[slot]))) { error = "damaged list of free slots"; return false; }
        if (slot == list_end) break;
        seen.set(slot);
    }
    used = N - seen.count();
    return true;
}

bool read_state(ByteReader& in, LevelState& state, std::string& error) {
    state.level_id = in.get<uint16_t>();
    state.gravity = in.get<double>();
    state.step_up = in.get<uint16_t>();
    const auto maps = in.get<uint16_t>();
    if (!in.ok() || maps > 32) { error = "not a level state"; return false; }
    for (int i = 0; i < maps; ++i)
        if (!read_map(in, state, error)) return false;
    state.cd_track = in.get<int32_t>();
    state.ambient_red = in.get<uint8_t>();
    state.ambient_green = in.get<uint8_t>();
    state.ambient_blue = in.get<uint8_t>();
    state.view_x = in.get<int32_t>();
    state.view_y = in.get<int32_t>();
    const auto focus = in.get<uint16_t>();
    for (int i = 0; i < focus && in.ok(); ++i) state.focus.push_back(in.get<int16_t>());
    if (in.get<uint16_t>() != object_marker) { error = "the marker of the object list is missing"; return false; }
    const auto objects = in.get<uint16_t>();
    for (int i = 0; i < objects && in.ok(); ++i) state.objects.push_back(read_object(in));
    if (!in.ok()) { error = "truncated objects"; return false; }
    if (!read_areas(in, state.areas, false, error) || !read_areas(in, state.area_lights, true, error)) return false;
    const auto lights = in.get<uint16_t>();
    for (int i = 0; i < lights && in.ok(); ++i) {
        PointLight light;
        light.index = in.get<uint16_t>();
        light.x = in.get<int16_t>();
        light.y = in.get<int16_t>();
        light.z = in.get<int16_t>();
        light.red = in.get<uint8_t>() / 255.0;
        light.green = in.get<uint8_t>() / 255.0;
        light.blue = in.get<uint8_t>() / 255.0;
        light.range = in.get<uint16_t>();
        state.lights.push_back(light);
    }
    const auto paths = in.get<uint32_t>();
    if (!in.ok() || paths > in.left() / 24) { error = "truncated path points"; return false; }
    for (uint32_t i = 0; i < paths; ++i) {
        PathPoint point;
        point.x = in.get<int16_t>();
        point.y = in.get<int16_t>();
        point.z = in.get<int16_t>();
        const auto links = in.get<uint16_t>();
        for (int n = 0; n < 8; ++n)
            if (const auto link = in.get<uint16_t>(); n < links) point.links.push_back(link);
        state.paths.push_back(std::move(point));
    }
    if (const Bytes raw = in.take(sizeof state.globals); !raw.empty()) std::memcpy(state.globals.data(), raw.data(), raw.size());
    size_t used = 0;
    if (!free_slots<256>(in, used, error)) return false;
    for (size_t i = 0; i < used; ++i) {
        const int slot = in.get<uint16_t>();
        const auto length = in.get<uint16_t>();
        state.pictures.push_back({slot, std::string(ByteReader::text(in.take(length)))});
    }
    if (!free_slots<256>(in, used, error)) return false;
    for (size_t i = 0; i < used; ++i) {
        const int slot = in.get<uint16_t>();
        in.take(2); // how often it was still to be repeated
        const auto length = in.get<uint16_t>();
        state.sounds.push_back({slot, std::string(ByteReader::text(in.take(length)))});
    }
    if (!free_slots<8>(in, used, error)) return false;
    in.take(used * 10); // size of the drawing buffers of scripts
    if (!in.ok()) { error = "truncated level state"; return false; }
    if (in.left()) { error = std::format("{} bytes after the level state", in.left()); return false; }
    return true;
}

bool read_header(ByteReader& in, SavedGameHeader& header, std::string& error) {
    const auto name_length = in.get<uint16_t>();
    header.name = ByteReader::text(in.take(name_length));
    const Bytes picture = in.take(size_t{thumbnail_side} * thumbnail_side * 2);
    const auto path_length = in.get<uint16_t>();
    header.level_path = ByteReader::text(in.take(path_length));
    if (!in.ok() || name_length > 80) { error = "not a saved game"; return false; }
    header.thumbnail = {thumbnail_side, thumbnail_side, {}};
    header.thumbnail.rgba.reserve(picture.size() / 2);
    ByteReader pixels(picture); // in the format of the screen, which is 565 on every card that the program was written for
    while (pixels.left()) header.thumbnail.rgba.push_back(rgba_from_565(pixels.get<uint16_t>()));
    header.level_id = ByteReader(in).get<uint16_t>();
    return true;
}
} // namespace

const SavedObject* LevelState::hero() const {
    const auto found = std::ranges::find(objects, 0, &SavedObject::handle);
    return found == objects.end() ? nullptr : &*found;
}

std::optional<LevelState> parse_level_state(Bytes data, std::string& error) {
    ByteReader in(data);
    LevelState state;
    if (!read_state(in, state, error)) return std::nullopt;
    return state;
}

std::optional<SavedGameHeader> parse_saved_game_header(Bytes data, std::string& error) {
    ByteReader in(data);
    SavedGameHeader header;
    if (!read_header(in, header, error)) return std::nullopt;
    return header;
}

std::optional<SavedGame> parse_saved_game(Bytes data, std::string& error) {
    ByteReader in(data);
    SavedGameHeader header;
    SavedGame game;
    if (!read_header(in, header, error) || !read_state(in, game.state, error)) return std::nullopt;
    game.name = std::move(header.name);
    game.thumbnail = std::move(header.thumbnail);
    game.level_path = std::move(header.level_path);
    return game;
}
} // namespace ijh::formats
