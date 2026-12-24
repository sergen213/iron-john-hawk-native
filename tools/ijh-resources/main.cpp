// Command-line program that looks into the game's own files. It never writes to the game folder.
#include "formats/save.h"
#include "render.h"
#include <algorithm>
#include <charconv>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <ranges>
#include <set>

using namespace ijh::formats;
namespace fs = std::filesystem;
namespace {
constexpr std::string_view usage = R"(Usage: ijh-resources COMMAND --game-dir FOLDER [OPTIONS]

Commands:
  list [PATTERN]          Paths, types and sizes; PATTERN may hold * and ?
  list-types              The types of resources and how many there are
  statistics              Numbers for archives, pictures, animations, levels and scripts
  inspect NAME            Everything that is known about one resource
  script NAME             Source text of a compiled script module
  validate                Parse every resource; exit code 1 if one fails
  verify-references       Find files that levels and scripts name but that do not exist
  extract PATTERN         Copy resources as they are (--output FOLDER)
  render NAME             Draw a picture, animation, font or level (--output FILE.png)

Options:
  --game-dir FOLDER       Folder of the installed or imported game
  --output PATH           Target of extract and render
  --direction N           render: one direction of an animation, 0 to 7
  --frame N               render: one frame instead of all
  --shadow                render: animations with their shadows
  --layers A,B            render: layers of a level (default: tiles)
                          tiles, objects, masks, solids, triggers, lights, paths, edges, all

Names are those of the game, for example LEVELS\1BEACH\BEACH\BCH0_0.TGA. Case does not matter and / works as well.
)";

struct Options {
    std::string command, name;
    fs::path game, output;
    ijh::tool::RenderOptions render;
};

template <class... A> void say(std::format_string<A...> format, A&&... args) { std::cout << std::format(format, std::forward<A>(args)...) << '\n'; }

// Nothing on success, otherwise what is wrong with the arguments.
std::string parse(std::span<char* const> args, Options& options) {
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string_view arg = args[i];
        std::string_view value;
        const bool takes_value = arg == "--game-dir" || arg == "--output" || arg == "--direction" || arg == "--frame" || arg == "--layers";
        if (takes_value) {
            if (++i == args.size()) return std::format("{} needs a value", arg);
            value = args[i];
        }
        if (arg == "--game-dir") options.game = value;
        else if (arg == "--output") options.output = value;
        else if (arg == "--shadow") options.render.shadow = true;
        else if (arg == "--direction" || arg == "--frame") {
            int number = 0;
            const auto result = std::from_chars(value.data(), value.data() + value.size(), number);
            if (value.empty() || result.ec != std::errc{} || result.ptr != value.data() + value.size()) return std::format("{}: {} is not a number", arg, value);
            (arg == "--frame" ? options.render.frame : options.render.direction) = number;
        } else if (arg == "--layers") {
            options.render.layers.clear();
            for (const auto part : std::views::split(value, ',')) {
                const std::string_view layer(part.begin(), part.end());
                if (layer == "all") options.render.layers.insert(std::begin(ijh::tool::level_layers), std::end(ijh::tool::level_layers));
                else if (std::ranges::contains(ijh::tool::level_layers, layer)) options.render.layers.emplace(layer);
                else return std::format("unknown layer {}", layer);
            }
        } else if (arg.starts_with("--")) return std::format("unknown option {}", arg);
        else if (options.command.empty()) options.command = arg;
        else if (options.name.empty()) options.name = arg;
        else return std::format("unexpected argument {}", arg);
    }
    return {};
}

bool matches(std::string_view pattern, std::string_view name) { // * and ?
    size_t p = 0, n = 0, star = std::string_view::npos, mark = 0;
    while (n < name.size()) {
        if (p < pattern.size() && (pattern[p] == '?' || (pattern[p] != '*' && pattern[p] == name[n]))) { ++p; ++n; }
        else if (p < pattern.size() && pattern[p] == '*') { star = p++; mark = n; }
        else if (star != std::string_view::npos) { p = star + 1; n = ++mark; }
        else return false;
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

std::vector<Resource> select(const std::vector<Resource>& all, std::string_view pattern) {
    if (pattern.empty()) return all;
    const std::string wanted = normalise_name(pattern);
    std::vector<Resource> result;
    for (const Resource& r : all)
        if (matches(wanted, normalise_name(r.path))) result.push_back(r);
    return result;
}

// One resource; also finds the compiled file for the name of a text.
std::optional<Resource> find(const GameFiles& files, const std::vector<Resource>& all, std::string_view name) {
    for (const std::string& wanted : {normalise_name(name), GameFiles::compiled_name(name)}) {
        const auto found = std::ranges::find_if(all, [&](const Resource& r) { return same_nocase(r.path, wanted); });
        if (found != all.end() && files.contains(wanted)) return *found;
    }
    return std::nullopt;
}

std::string_view coding_name(Coding coding) {
    static constexpr std::string_view names[] = {"empty", "opaque 16 bit", "keyed 16 bit", "runs of 16-bit colours", "runs of palette indices", "shadow runs",
        "runs of palette indices with regions"};
    return names[static_cast<size_t>(coding)];
}

void show_level(const GameFiles& files, const std::string& path) {
    std::string error;
    const auto data = load_level(files, path, error);
    if (!data) { say("error: {}", error); return; }
    const Level& level = data->level;
    say("level id        {}", level.id.value_or(-1));
    say("loading picture {}", level.loading_picture.empty() ? "(none)" : level.loading_picture);
    say("CD track        {}", level.cd_track.value_or(-1));
    say("ambient colour  {:.2f} {:.2f} {:.2f}", level.ambient_red, level.ambient_green, level.ambient_blue);
    say("gravity         {}   step up {}", level.gravity, level.step_up);
    for (const LevelMap& map : level.maps)
        say("map {}           {}x{} tiles of {}x{}, {} different", map.id, map.width, map.height, map.tile_width, map.tile_height, level.tiles.size());
    int solid = 0, trigger = 0, light = 0, masks = 0;
    for (const Area& area : data->areas) {
        ++(area.kind == Area::Kind::solid ? solid : area.kind == Area::Kind::trigger ? trigger : light);
        masks += area.mask.kind != 0;
    }
    for (const AreaMaskRef& ref : level.area_masks) say("area file       {} at {},{}", ref.file, ref.offset_x, ref.offset_y);
    say("areas           {} solid, {} trigger, {} light; {} with a mask; {} path points", solid, trigger, light, masks, data->paths.size());
    for (const PointLight& p : level.lights)
        say("point light {}   {},{},{} colour {:.2f} {:.2f} {:.2f} range {}", p.index, p.x, p.y, p.z, p.red, p.green, p.blue, p.range);
    for (const LevelExit& exit : data->exits) say("exit            {} (procedure {}, line {})", exit.level, exit.procedure, exit.line);
    say("global script   {}", level.script);
    for (const ObjectHandle& handle : level.handles) {
        const auto count = std::ranges::count(level.objects, handle.id, &Placement::handle);
        say("handle {:<3} {:>3} objects, {} actions, script {}", handle.id, count, handle.actions.size(), handle.script);
        for (const Action& action : handle.actions) {
            if (action.kind == Action::Kind::file) say("    action {:<3} {}", action.id, action.sprite);
            else if (action.kind == Action::Kind::reversed) say("    action {:<3} action {} backwards", action.id, action.source);
            else say("    action {:<3} action {}, frame {}, {} frames", action.id, action.source, action.first_frame, action.count);
        }
    }
    for (const Placement& o : level.objects)
        say("object {:<4} handle {:<3} at {},{},{} direction {} action {}", o.index ? std::to_string(*o.index) : "free", o.handle, o.x, o.y, o.z, o.direction, o.action);
}

void show_state(const LevelState& state) {
    say("level id        {}", state.level_id);
    for (const LevelMap& map : state.maps) say("map {}           {}x{} tiles of {}x{}", map.id, map.width, map.height, map.tile_width, map.tile_height);
    say("CD track        {}   ambient {} {} {}   view {},{}", state.cd_track, state.ambient_red, state.ambient_green, state.ambient_blue, state.view_x, state.view_y);
    say("objects         {}, areas {}, area lights {}, point lights {}, path points {}", state.objects.size(), state.areas.size(), state.area_lights.size(),
        state.lights.size(), state.paths.size());
    if (const SavedObject* hero = state.hero()) say("hero            {:.0f},{:.0f},{:.0f} direction {} health {}", hero->x, hero->y, hero->z, hero->direction, hero->locals[9]);
    say("bullets {}  shells {}  rockets {}  dynamite {}  health packs {}  weapon {}", state.globals[154], state.globals[168], state.globals[169], state.globals[156],
        state.globals[157], state.globals[161]);
    for (const auto& r : state.pictures) say("picture {:<3}     {}", r.slot, r.path);
    for (const auto& r : state.sounds) say("sound {:<3}       {}", r.slot, r.path);
}

int inspect(const GameFiles& files, const Resource& resource) {
    const Bytes data = files.read(resource.path).value_or(Bytes{});
    say("path            {}", resource.path);
    say("type            {} ({})", type_name(resource.type), type_description(resource.type));
    say("size            {}", data.size());
    say("in              {}", resource.archive < 0 ? "loose file" : files.archives()[static_cast<size_t>(resource.archive)].path.string());
    std::string error;
    switch (resource.type) {
    case ResourceType::picture:
        if (const auto tga = parse_tga(data, error))
            say("picture         {}x{}{}{}", tga->width, tga->height, tga->packed ? ", packed" : "", tga->has_key() ? ", with transparent pixels" : "");
        break;
    case ResourceType::sprite:
        if (const auto sprite = parse_gav(data, error)) {
            say("version         {}, {} directions ({} stored), {} frames each", sprite->version, sprite->directions, sprite->stored_directions, sprite->frame_count);
            say("palette         {}", sprite->palette ? "yes" : "no");
            say("pictures        {}, shadows {}", sprite->pictures.size(), sprite->shadows.size());
            for (size_t i = 0; i < sprite->pictures.size(); ++i) {
                const auto& p = sprite->pictures[i];
                say("  picture {:<4} {}x{} origin {},{} {}", i, p.width, p.height, p.origin_x, p.origin_y, coding_name(p.coding));
            }
            for (int d = 0; d < sprite->directions; ++d)
                for (int i = 0; i < sprite->frame_count; ++i) {
                    const SpriteFrame& frame = sprite->frame(d, i);
                    std::string text = std::format("  direction {} frame {:<3} move {},{},{}", d, i, frame.move_x, frame.move_y, frame.move_z);
                    for (const FramePart& part : frame.parts) switch (part.kind) {
                        case FramePart::Kind::picture: text += std::format("; picture {} at {},{}{}", part.picture, part.x, part.y, part.mirrored ? " mirrored" : ""); break;
                        case FramePart::Kind::sound: text += "; sound " + part.sound; break;
                        case FramePart::Kind::body: text += std::format("; body radius {} height {}", part.radius, part.height); break;
                        case FramePart::Kind::point: text += std::format("; point {} at {},{},{}", part.id, part.x, part.y, part.z); break;
                        }
                    say("{}", text);
                }
        }
        break;
    case ResourceType::sprite_picture:
        if (const auto p = parse_rle(data, error)) say("picture         {}x{} origin {},{} {}", p->width, p->height, p->origin_x, p->origin_y, coding_name(p->coding));
        break;
    case ResourceType::font:
        if (const auto font = normalise_name(resource.path).ends_with(".yaf") ? parse_yaf(data, error) : parse_fnt(data, error))
            say("font            {} pixels high, strip of {}", font->height, font->strip_width);
        break;
    case ResourceType::script:
        if (const auto module = parse_script(data, error)) {
            say("strings         {}", std::ranges::count_if(module->strings, [](const auto& s) { return s.has_value(); }));
            say("procedures      {}", module->procedures.size());
            static constexpr std::string_view kinds[] = {"level", "movie", "sound", "picture"};
            for (const auto& ref : script_references(*module))
                say("  {:<8} {} (procedure {}, line {})", kinds[static_cast<size_t>(ref.kind)], ref.path, ref.procedure, ref.line);
        }
        break;
    case ResourceType::areas:
        if (const auto file = parse_arm(data, error)) {
            static constexpr std::string_view kinds[] = {"solid", "trigger", "light"};
            for (size_t i = 0; i < file->areas.size(); ++i) {
                const Area& a = file->areas[i];
                say("  area {:<4} {:<8} id {:<4} x {}-{} y {}-{} z {}-{} {} points{}", i, kinds[static_cast<size_t>(a.kind)], a.id, a.left, a.right, a.top_y, a.bottom_y,
                    a.bottom, a.top, a.points.size(), a.mask.kind ? std::format(", mask {},{} to {},{}", a.mask.left, a.mask.top, a.mask.right, a.mask.bottom) : "");
            }
            for (size_t i = 0; i < file->paths.size(); ++i) {
                std::string links;
                for (const auto link : file->paths[i].links) links += std::format(" {}", link);
                say("  path point {:<4} {},{},{} to{}", i, file->paths[i].x, file->paths[i].y, file->paths[i].z, links);
            }
        }
        break;
    case ResourceType::level: show_level(files, resource.path.substr(0, resource.path.size() - 1) + "txt"); break;
    case ResourceType::level_state:
        if (const auto state = parse_level_state(data, error)) show_state(*state);
        break;
    case ResourceType::saved_game:
        if (const auto game = parse_saved_game(data, error)) {
            say("name            {}", game->name);
            say("level           {}", game->level_path);
            show_state(game->state);
        }
        break;
    default: break;
    }
    if (error.empty()) return 0;
    std::cerr << resource.path << ": " << error << '\n';
    return 1;
}

int validate(const GameFiles& files, const std::vector<Resource>& all) {
    std::map<ResourceType, std::pair<int, int>> counts; // all, failed
    int failed = 0;
    for (const auto& problem : files.problems()) { say("FAIL {}: {}", problem.file, problem.reason); ++failed; }
    for (const Resource& resource : all) {
        auto& [total, bad] = counts[resource.type];
        ++total;
        std::vector<std::string> notes;
        if (const auto error = check_resource(files, resource, notes)) { say("FAIL {}: {}", resource.path, *error); ++bad; ++failed; }
        for (const auto& note : notes) say("NOTE {}: {}", resource.path, note);
    }
    say("{} archives, {} resources", files.archives().size(), all.size());
    for (const auto& [type, count] : counts)
        say("  {:<15}{:>5} read, {} failed{}", type_name(type), count.first - count.second, count.second, type == ResourceType::other ? " (not checked)" : "");
    say("{}", failed ? std::format("{} problems", failed) : "PASS");
    return failed ? 1 : 0;
}

int verify_references(const GameFiles& files) {
    std::map<std::string, std::set<std::string>> missing; // file, named by
    size_t checked = 0;
    const auto need = [&](std::string_view path, const std::string& by, bool compiled = false) {
        ++checked;
        if (!files.contains(path) && !(compiled && files.contains(GameFiles::compiled_name(path)))) missing[normalise_name(path)].insert(by);
    };
    int broken = 0;
    std::set<std::string> scripts, sprites;
    const auto script = [&](const std::string& path, const std::string& by) {
        need(path, by, true);
        if (!scripts.insert(normalise_name(path)).second) return;
        std::string error;
        const auto module = load_script(files, path, error);
        if (!module) return;
        for (const ScriptReference& ref : script_references(*module)) {
            if (ref.path.contains('%')) continue; // completed by the script while it runs
            switch (ref.kind) {
            case ScriptReference::Kind::movie: need("videos\\" + ref.path, path); break;
            case ScriptReference::Kind::level: need(ref.path, path, true); break;
            default: need(ref.path, path); break;
            }
        }
    };
    for (const std::string& path : find_levels(files)) {
        std::string error;
        const auto data = load_level(files, path, error);
        if (!data) { say("BROKEN {}", error); ++broken; continue; }
        const Level& level = data->level;
        for (const auto& tile : level.tiles) need(tile, path);
        if (!level.loading_picture.empty()) need(level.loading_picture, path);
        if (!level.script.empty()) script(level.script, path);
        if (level.cd_track.value_or(-1) > 1) need(std::format("music\\track{:02}.wav", *level.cd_track), path);
        for (const ObjectHandle& handle : level.handles) {
            if (!handle.script.empty()) script(handle.script, path);
            for (const Action& action : handle.actions) {
                if (action.kind != Action::Kind::file) continue;
                need(action.sprite, path);
                if (!sprites.insert(normalise_name(action.sprite)).second) continue;
                const auto sprite = load_sprite(files, action.sprite, error);
                if (!sprite) continue;
                for (const auto& frame : sprite->frames)
                    for (const auto& part : frame.parts)
                        if (part.kind == FramePart::Kind::sound) need("sound\\" + part.sound, action.sprite);
            }
        }
        for (const Placement& object : level.objects)
            if (!level.handle(object.handle)) { say("BROKEN {}: an object uses handle {}, which does not exist", path, object.handle); ++broken; }
    }
    for (const auto& [file, users] : missing) {
        std::string by;
        for (const auto& user : users) by += (by.empty() ? "" : ", ") + user;
        say("MISSING {} (named by {})", file, by);
    }
    say("{} references, {} files missing, {} broken", checked, missing.size(), broken);
    return missing.empty() && !broken ? 0 : 1;
}

int statistics(const GameFiles& files, const std::vector<Resource>& all) {
    for (const auto& archive : files.archives()) {
        uint64_t size = 0;
        for (const auto& entry : archive.gob.entries()) size += entry.size;
        say("{:<32}{:>4} entries {:>10} bytes", archive.folder, archive.gob.entries().size(), size);
    }
    uint64_t pixels = 0;
    int frames = 0, pictures = 0, shadows = 0, sounds = 0, procedures = 0;
    size_t instructions = 0, areas = 0, masks = 0, path_points = 0;
    for (const Resource& resource : all) {
        const Bytes data = files.read(resource.path).value_or(Bytes{});
        std::string error;
        if (resource.type == ResourceType::picture) {
            if (const auto tga = parse_tga(data, error)) pixels += tga->pixels.size();
        } else if (resource.type == ResourceType::sprite) {
            if (const auto sprite = parse_gav(data, error)) {
                frames += static_cast<int>(sprite->frames.size());
                pictures += static_cast<int>(sprite->pictures.size());
                shadows += static_cast<int>(sprite->shadows.size());
                for (const auto& frame : sprite->frames) sounds += static_cast<int>(std::ranges::count(frame.parts, FramePart::Kind::sound, &FramePart::kind));
            }
        } else if (resource.type == ResourceType::script) {
            if (const auto module = parse_script(data, error)) {
                std::vector<Instruction> code;
                for (const auto& [number, words] : module->procedures) {
                    ++procedures;
                    if (decode_procedure(words, code, error)) instructions += code.size();
                }
            }
        } else if (resource.type == ResourceType::areas) {
            if (const auto file = parse_arm(data, error)) {
                areas += file->areas.size();
                path_points += file->paths.size();
                masks += static_cast<size_t>(std::ranges::count_if(file->areas, [](const Area& a) { return a.mask.kind != 0; }));
            }
        }
    }
    say("TGA pictures: {} million pixels", pixels / 1000000);
    say("Animations: {} frames, {} pictures, {} shadows, {} frames with a sound", frames, pictures, shadows, sounds);
    say("Scripts: {} procedures, {} instructions", procedures, instructions);
    say("Areas: {}, {} with a mask, {} path points", areas, masks, path_points);
    for (const std::string& path : find_levels(files)) {
        std::string error;
        if (const auto data = load_level(files, path, error)) {
            const LevelMap* map = data->level.map(0);
            say("{:<40} id {} {}x{} tiles, {} objects, {} areas, {} point lights, {} exits", path, data->level.id.value_or(-1), map ? map->width : 0, map ? map->height : 0,
                data->level.objects.size(), data->areas.size(), data->level.lights.size(), data->exits.size());
        } else say("{}", error);
    }
    return 0;
}

// The game folder must stay as it is.
bool inside(const fs::path& path, const fs::path& folder) {
    std::error_code code;
    const auto target = fs::weakly_canonical(fs::absolute(path, code), code), root = fs::weakly_canonical(folder, code);
    return std::ranges::mismatch(root, target).in1 == root.end();
}

int extract(const GameFiles& files, const std::vector<Resource>& all, const Options& options) {
    if (options.output.empty() || options.name.empty()) { std::cerr << "extract needs a name or pattern and --output FOLDER\n"; return 2; }
    if (inside(options.output, options.game)) { std::cerr << "the output must not be in the game folder\n"; return 2; }
    const auto chosen = select(all, options.name);
    if (chosen.empty()) { std::cerr << options.name << ": nothing found\n"; return 1; }
    for (const Resource& resource : chosen) {
        fs::path target = options.output;
        bool safe = true;
        for (const auto part : std::views::split(resource.path, '\\')) {
            const std::string_view name(part.begin(), part.end());
            safe &= !name.empty() && name != "." && name != ".." && !name.contains('/');
            target /= name;
        }
        const auto data = files.read(resource.path);
        std::error_code code;
        fs::create_directories(target.parent_path(), code);
        std::ofstream file;
        if (safe && data) file.open(target, std::ios::binary);
        if (!file || !file.write(reinterpret_cast<const char*>(data->data()), static_cast<std::streamsize>(data->size())) || !file.flush()) {
            std::cerr << resource.path << ": cannot be written to " << target.string() << '\n';
            return 1;
        }
    }
    say("{} files written to {}", chosen.size(), options.output.string());
    return 0;
}

int run(const Options& options) {
    static constexpr std::string_view commands[] = {"list", "list-types", "statistics", "inspect", "script", "validate", "verify-references", "extract", "render"};
    if (!std::ranges::contains(commands, options.command)) { std::cerr << "unknown command " << options.command << "\n\n" << usage; return 2; }
    if (options.game.empty()) { std::cerr << "--game-dir is missing\n"; return 2; }
    std::string error;
    const auto files = GameFiles::open(options.game, error);
    if (!files) { std::cerr << error << '\n'; return 1; }
    const auto all = list_resources(*files);
    if (options.command == "list") {
        const auto chosen = select(all, options.name);
        for (const Resource& r : chosen) say("{:<15}{:>10}  {}", type_name(r.type), r.size, r.path);
        return chosen.empty();
    }
    if (options.command == "list-types") {
        for (int i = 0; i < resource_type_count; ++i) {
            const auto type = static_cast<ResourceType>(i);
            const auto count = type == ResourceType::archive ? static_cast<std::ptrdiff_t>(files->archives().size()) : std::ranges::count(all, type, &Resource::type);
            say("{:<15}{:>5}  {}", type_name(type), count, type_description(type));
        }
        return 0;
    }
    if (options.command == "statistics") return statistics(*files, all);
    if (options.command == "validate") return validate(*files, all);
    if (options.command == "verify-references") return verify_references(*files);
    if (options.command == "extract") return extract(*files, all, options);

    if (options.name.empty()) { std::cerr << options.command << " needs the name of a resource\n"; return 2; }
    const auto resource = find(*files, all, options.name);
    if (!resource) { std::cerr << options.name << ": not found\n"; return 1; }
    if (options.command == "inspect") return inspect(*files, *resource);
    if (options.command == "script") {
        const auto module = load_script(*files, resource->path, error);
        if (!module || resource->type != ResourceType::script) { std::cerr << (error.empty() ? options.name + ": not a compiled script" : error) << '\n'; return 1; }
        std::cout << list_script(*module, load_script_names(*files));
        return 0;
    }
    if (options.output.empty()) { std::cerr << "render needs --output FILE.png\n"; return 2; }
    if (inside(options.output, options.game)) { std::cerr << "the output must not be in the game folder\n"; return 2; }
    std::optional<Image> image;
    if (resource->type == ResourceType::saved_game) {
        if (auto header = parse_saved_game_header(files->read(resource->path).value_or(Bytes{}), error)) image = std::move(header->thumbnail);
    } else image = ijh::tool::render(*files, *resource, options.render, error);
    if (!image || !write_png(options.output, *image, error)) { std::cerr << options.name << ": " << error << '\n'; return 1; }
    say("{}x{} written to {}", image->width, image->height, options.output.string());
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    Options options;
    const std::string problem = parse({argv + 1, static_cast<size_t>(argc - 1)}, options);
    if (!problem.empty()) { std::cerr << problem << "\n\n" << usage; return 2; }
    if (options.command.empty() || options.command == "help") { std::cout << usage; return options.command.empty() ? 2 : 0; }
    return run(options);
}
