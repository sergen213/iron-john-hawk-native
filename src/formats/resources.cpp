#include "formats/resources.h"
#include "formats/save.h"
#include <algorithm>
#include <format>
#include <set>

namespace ijh::formats {
namespace {
struct TypeInfo { std::string_view name, description; };
constexpr TypeInfo types[] = {
    {"archive", "GOB archive"},
    {"picture", "TGA picture, 16 bit"},
    {"sprite", "GAV animation"},
    {"sprite-picture", "RLE file, one sprite picture"},
    {"script", "compiled script module (.X)"},
    {"level", "compiled level description (.Y)"},
    {"areas", "ARM file: areas, masks, lights, path points"},
    {"level-size", "memory that a level needs, for the loading bar (.SIZ)"},
    {"script-text", "source text of a script (.SCR)"},
    {"text", "text: definitions, credits, level description"},
    {"font", "YAF or FNT font"},
    {"saved-game", "SAVE.SAV"},
    {"level-state", "state of a visited level (.LVL)"},
    {"sound", "WAV sound or music"},
    {"movie", "Smacker movie"},
    {"program", "program or library"},
    {"other", "unknown to this tool"},
};
static_assert(std::size(types) == resource_type_count);

std::string text_of(Bytes data) { return std::string(ByteReader::text(data)); }
IncludeLoader includes(const GameFiles& files) {
    return [&files](std::string_view path) -> std::optional<std::string> {
        const auto data = files.read(path);
        return data ? std::optional(text_of(*data)) : std::nullopt;
    };
}
std::optional<Bytes> need(const GameFiles& files, std::string_view path, std::string& error) {
    auto data = files.read(path);
    if (!data) error = std::format("{}: not found", path);
    return data;
}
template <class T> std::optional<T> named(std::optional<T> value, std::string_view path, std::string& error) {
    if (!value) error = std::format("{}: {}", path, error);
    return value;
}

std::optional<std::string> check_sprite(Bytes data, std::vector<std::string>& notes) {
    std::string error;
    const auto sprite = parse_gav(data, error);
    if (!sprite) return error;
    std::vector<PixelRun> runs;
    for (const auto* list : {&sprite->pictures, &sprite->shadows})
        for (const SpritePicture& picture : *list) {
            if (!decode_runs(picture, runs, error)) return error;
            if (!sprite->palette && (picture.coding == Coding::runs8 || picture.coding == Coding::runs8_regions)) return "no palette";
        }
    for (size_t i = 0; i < sprite->shadows.size(); ++i)
        if (!shadow_is_sound(sprite->shadows[i])) notes.push_back(std::format("the rows of shadow {} do not fit its width", i));
    for (size_t i = 0; i < sprite->pictures.size(); ++i)
        if (sprite->pictures[i].coding == Coding::empty) notes.push_back(std::format("picture {} is empty", i));
    if (sprite->version == 5 && sprite->shadow_refs.empty()) notes.push_back("shadow table without pictures");
    return std::nullopt;
}

std::optional<std::string> check_areas(Bytes data) {
    std::string error;
    const auto file = parse_arm(data, error);
    if (!file) return error;
    std::vector<MaskRun> runs;
    for (size_t i = 0; i < file->areas.size(); ++i)
        if (!decode_mask(file->areas[i].mask, runs)) return std::format("area {} has a damaged mask", i);
    return std::nullopt;
}
} // namespace

std::string_view type_name(ResourceType type) { return types[static_cast<size_t>(type)].name; }
std::string_view type_description(ResourceType type) { return types[static_cast<size_t>(type)].description; }

ResourceType resource_type(std::string_view path) {
    const std::string name = normalise_name(path);
    static constexpr std::pair<std::string_view, ResourceType> endings[] = {
        {".gob", ResourceType::archive}, {".tga", ResourceType::picture}, {".gav", ResourceType::sprite}, {".rle", ResourceType::sprite_picture},
        {".x", ResourceType::script}, {".y", ResourceType::level}, {".arm", ResourceType::areas}, {".siz", ResourceType::level_size},
        {".scr", ResourceType::script_text}, {".txt", ResourceType::text}, {".yaf", ResourceType::font}, {".fnt", ResourceType::font},
        {".sav", ResourceType::saved_game}, {".lvl", ResourceType::level_state}, {".wav", ResourceType::sound}, {".smk", ResourceType::movie},
        {".exe", ResourceType::program}, {".dll", ResourceType::program}};
    for (const auto& [ending, type] : endings)
        if (name.ends_with(ending)) return type;
    return ResourceType::other;
}

std::vector<Resource> list_resources(const GameFiles& files) {
    std::vector<Resource> list;
    for (size_t i = 0; i < files.archives().size(); ++i) {
        const auto& archive = files.archives()[i];
        std::string folder = archive.path.lexically_relative(files.root()).replace_extension().generic_string();
        std::ranges::replace(folder, '/', '\\');
        for (const GobEntry& entry : archive.gob.entries())
            list.push_back({folder + '\\' + entry.name, resource_type(entry.name), entry.size, static_cast<int>(i)});
    }
    for (const auto& file : files.loose()) {
        std::error_code code;
        const auto size = std::filesystem::file_size(file.path, code);
        std::string path = file.path.lexically_relative(files.root()).generic_string();
        std::ranges::replace(path, '/', '\\');
        list.push_back({std::move(path), resource_type(file.name), code ? 0 : size, -1});
    }
    std::ranges::sort(list, {}, [](const Resource& r) { return normalise_name(r.path); });
    return list;
}

std::optional<std::string> check_resource(const GameFiles& files, const Resource& resource, std::vector<std::string>& notes) {
    const auto signature = [&](std::string_view expected) -> std::optional<std::string> {
        std::string error;
        const auto data = files.read(resource.path);
        if (!data) return "cannot be read";
        if (ByteReader::text(*data).starts_with(expected)) return std::nullopt;
        return std::format("does not start with {}", expected);
    };
    if (resource.type == ResourceType::other) return std::nullopt;
    const auto data = files.read(resource.path);
    if (!data) return "cannot be read";
    if (data->empty()) notes.push_back("the file is empty");
    std::string error;
    bool ok = true;
    switch (resource.type) {
    case ResourceType::picture: ok = parse_tga(*data, error).has_value(); break;
    case ResourceType::sprite: return check_sprite(*data, notes);
    case ResourceType::sprite_picture: {
        const auto picture = parse_rle(*data, error);
        std::vector<PixelRun> runs;
        ok = picture && decode_runs(*picture, runs, error);
        break;
    }
    case ResourceType::script: ok = parse_script(*data, error).has_value(); break;
    case ResourceType::level: ok = parse_level(*data, error).has_value(); break;
    case ResourceType::areas: return check_areas(*data);
    case ResourceType::level_size:
        if (data->size() != 4) return std::format("{} bytes instead of 4", data->size());
        break;
    case ResourceType::script_text: { // modules that others include are read on their own; only the words have to make sense
        std::vector<std::string> unknown;
        ok = compile_script(text_of(*data), resource.path, [](std::string_view) { return std::optional<std::string>(""); }, unknown, error).has_value();
        break;
    }
    case ResourceType::text: {
        const auto text = ByteReader::text(*data);
        if (text.contains('\0')) return "holds binary data";
        break;
    }
    case ResourceType::font:
        ok = (normalise_name(resource.path).ends_with(".yaf") ? parse_yaf(*data, error) : parse_fnt(*data, error)).has_value();
        break;
    case ResourceType::saved_game: ok = parse_saved_game(*data, error).has_value(); break;
    case ResourceType::level_state: ok = parse_level_state(*data, error).has_value(); break;
    case ResourceType::sound: return signature("RIFF");
    case ResourceType::movie: return signature("SMK");
    case ResourceType::program: return signature("MZ");
    case ResourceType::archive: case ResourceType::other: break;
    }
    return ok ? std::nullopt : std::optional(error);
}

std::optional<ScriptModule> load_script(const GameFiles& files, std::string_view path, std::string& error) {
    if (const auto compiled = files.read(GameFiles::compiled_name(path))) return named(parse_script(*compiled, error), path, error);
    const auto data = need(files, path, error);
    if (!data) return std::nullopt;
    std::vector<std::string> unknown;
    auto module = compile_script(text_of(*data), std::string(path), includes(files), unknown, error);
    if (module && !unknown.empty()) { error = std::format("{}: unknown name {}", path, unknown.front()); return std::nullopt; }
    return module;
}

ScriptNames load_script_names(const GameFiles& files) {
    ScriptNames names;
    const auto read = [&](std::string_view path, auto&& take) {
        const auto data = files.read(path);
        if (!data) return;
        TextReader reader(text_of(*data), std::string(path), includes(files));
        while (reader.word()) {}
        for (const auto& [key, definition] : reader.definitions()) take(definition);
    };
    read(R"(script\ident.txt)", [&](const TextReader::Definition& d) {
        if (d.value < 20000) return;
        // Many variables have a general name like G154 and one that tells its purpose.
        auto& name = names.variables[d.value];
        if (name.empty() || same_nocase(name, variable_name(d.value))) name = d.name;
    });
    read(R"(script\event.txt)", [&](const TextReader::Definition& d) { names.events.emplace(d.value, d.name); });
    read(R"(script\procs.txt)", [&](const TextReader::Definition& d) { names.global_procedures.emplace(d.value, d.name); });
    return names;
}

std::optional<Sprite> load_sprite(const GameFiles& files, std::string_view path, std::string& error) {
    const auto data = need(files, path, error);
    return data ? named(parse_gav(*data, error), path, error) : std::nullopt;
}

std::optional<Tga> load_picture(const GameFiles& files, std::string_view path, std::string& error) {
    const auto data = need(files, path, error);
    return data ? named(parse_tga(*data, error), path, error) : std::nullopt;
}

std::vector<std::string> find_levels(const GameFiles& files) {
    std::set<std::string> levels;
    const auto look = [&](std::string name) {
        for (std::string_view leaf : {"\\level.y", "\\level.txt"})
            if (name.ends_with(leaf)) levels.insert(name.substr(0, name.size() - leaf.size()) + "\\level.txt");
    };
    for (const auto& archive : files.archives())
        for (const auto& entry : archive.gob.entries()) look(archive.folder + '\\' + normalise_name(entry.name));
    for (const auto& file : files.loose()) look(file.name);
    return {levels.begin(), levels.end()};
}

std::optional<LevelData> load_level(const GameFiles& files, std::string_view path, std::string& error) {
    LevelData result;
    result.path = normalise_name(path);
    auto data = files.read(GameFiles::compiled_name(path));
    if (!data) data = need(files, path, error);
    if (!data) return std::nullopt;
    auto level = named(parse_level(*data, error, includes(files)), path, error);
    if (!level) return std::nullopt;
    result.level = std::move(*level);
    for (const AreaMaskRef& ref : result.level.area_masks) {
        const auto raw = need(files, ref.file, error);
        if (!raw) return std::nullopt;
        auto areas = named(parse_arm(*raw, error), ref.file, error);
        if (!areas) return std::nullopt;
        move_areas(*areas, ref.offset_x, ref.offset_y);
        const auto base = static_cast<uint16_t>(result.paths.size());
        for (PathPoint& point : areas->paths) {
            for (uint16_t& link : point.links) link = static_cast<uint16_t>(link + base);
            result.paths.push_back(std::move(point));
        }
        std::ranges::move(areas->areas, std::back_inserter(result.areas));
    }
    std::set<std::string> scripts;
    for (const ObjectHandle& handle : result.level.handles) {
        if (handle.script.empty() || !scripts.insert(normalise_name(handle.script)).second) continue;
        std::string ignored; // a missing script is reported by verify-references, the rest of the level is still usable
        const auto module = load_script(files, handle.script, ignored);
        if (!module) continue;
        for (const ScriptReference& ref : script_references(*module))
            if (ref.kind == ScriptReference::Kind::level) result.exits.push_back({normalise_name(ref.path), ref.procedure, ref.line});
    }
    return result;
}

std::optional<ActionFrames> resolve_action(const ObjectHandle& handle, int action) {
    ActionFrames result;
    for (int depth = 0; depth < 8; ++depth) {
        const auto found = std::ranges::find(handle.actions, action, &Action::id);
        if (found == handle.actions.end()) return std::nullopt;
        if (found->kind == Action::Kind::file) { result.sprite = found->sprite; return result; }
        if (found->kind == Action::Kind::reversed) result.reversed = !result.reversed;
        else {
            result.first += found->first_frame;
            if (result.count < 0) result.count = found->count;
        }
        action = found->source;
    }
    return std::nullopt;
}

Image compose_map(const GameFiles& files, const Level& level, std::vector<std::string>& problems) {
    const LevelMap* const map = level.map(0);
    if (!map) { problems.push_back("the level has no map 0"); return {}; }
    Image image;
    if (int64_t{map->pixel_width()} * map->pixel_height() > int64_t{1} << 28) { problems.push_back("the map is too large"); return {}; }
    image.width = map->pixel_width();
    image.height = map->pixel_height();
    image.rgba.assign(static_cast<size_t>(image.width) * static_cast<size_t>(image.height), 0xff000000u);
    for (int y = 0; y < map->height; ++y)
        for (int x = 0; x < map->width; ++x) {
            const int cell = map->cell(x, y);
            if (!cell) continue;
            const std::string& name = level.tiles[static_cast<size_t>(cell - 1)];
            std::string error;
            const auto tile = load_picture(files, name, error);
            if (!tile) { problems.push_back(error); continue; }
            if (tile->width != map->tile_width || tile->height != map->tile_height)
                problems.push_back(std::format("{}: {}x{} instead of {}x{}", name, tile->width, tile->height, map->tile_width, map->tile_height));
            const int width = std::min(tile->width, map->tile_width);
            for (int row = 0; row < std::min(tile->height, map->tile_height); ++row) {
                const uint16_t* in = &tile->pixels[static_cast<size_t>(row) * static_cast<size_t>(tile->width)];
                uint32_t* out = &image.rgba[static_cast<size_t>(y * map->tile_height + row) * static_cast<size_t>(image.width) +
                                            static_cast<size_t>(x * map->tile_width)];
                std::transform(in, in + width, out, rgba_from_555);
            }
        }
    return image;
}
} // namespace ijh::formats
