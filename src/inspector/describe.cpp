#include "inspector/describe.h"
#include <format>

namespace ijh::inspector {
using namespace formats;
const char* const area_kinds[3] = {"solid", "trigger", "light"};
const char* const direction_names[8] = {"up", "up right", "right", "down right", "down", "down left", "left", "up left"};

QString coding_name(Coding coding) {
    static constexpr const char* names[] = {"empty", "16-bit colours", "16-bit colours with a key", "runs of 16-bit colours", "runs of palette numbers", "shadow", "runs of palette numbers with regions"};
    return names[size_t(coding)];
}
QString area_line(const Area& a, size_t i) {
    return QString("%1  %2%3  x %4-%5  y %6-%7  z %8-%9%10").arg(i).arg(area_kinds[size_t(a.kind)], a.id ? QString("  id %1").arg(a.id) : QString()).arg(a.left).arg(a.right).arg(a.top_y).arg(a.bottom_y)
        .arg(a.bottom).arg(a.top).arg(a.mask.kind ? "  with mask" : "");
}
void add_level_facts(Facts& f, const LevelData& data) {
    const formats::Level& level = data.level;
    f.group("Level");
    f.add("Number", level.id ? QString::number(*level.id) : "none");
    if (const LevelMap* map = level.map(0)) {
        f.add("Map", QString("%1 x %2 pixels").arg(map->pixel_width()).arg(map->pixel_height()));
        f.add("Tiles", QString("%1 x %2 of %3 x %4, %5 different").arg(map->width).arg(map->height).arg(map->tile_width).arg(map->tile_height).arg(level.tiles.size()));
    }
    f.add("Loading picture", level.loading_picture.empty() ? "none" : text(level.loading_picture));
    f.add("Music", level.cd_track ? QString("track %1").arg(*level.cd_track) : "none");
    f.add("Ambient light", QString("%1  %2  %3").arg(level.ambient_red).arg(level.ambient_green).arg(level.ambient_blue));
    f.add("Gravity", level.gravity);
    f.add("Step up", level.step_up);
    f.add("Global script", level.script);
    for (const AreaMaskRef& ref : level.area_masks) f.add("Area file", QString("%1 at %2, %3").arg(text(ref.file)).arg(ref.offset_x).arg(ref.offset_y));
    int count[3] = {}, masks = 0;
    for (const Area& a : data.areas) { ++count[size_t(a.kind)]; masks += a.mask.kind != 0; }
    f.add("Areas", QString("%1 solid, %2 trigger, %3 light").arg(count[0]).arg(count[1]).arg(count[2]));
    f.add("Masks", masks);
    f.add("Objects", QString("%1 of %2 kinds").arg(level.objects.size()).arg(level.handles.size()));
    f.add("Way points", data.paths.size());
    f.add("Point lights", level.lights.size());
}
void add_state_facts(Facts& f, const LevelState& state) {
    if (const SavedObject* hero = state.hero()) {
        f.group("Hero");
        f.add("Place", QString("%1, %2, height %3").arg(hero->x, 0, 'f', 0).arg(hero->y, 0, 'f', 0).arg(hero->z, 0, 'f', 0));
        f.add("Health", hero->locals[9]);
        for (const auto& [name, variable] : {std::pair{"Bullets", 154}, {"Shells", 168}, {"Rockets", 169}, {"Dynamite", 156}, {"Health packs", 157}, {"Weapon", 161}}) f.add(name, state.globals[size_t(variable)]);
    }
    f.group("Level state");
    f.add("Level number", state.level_id);
    f.add("View", QString("%1, %2").arg(state.view_x).arg(state.view_y));
    f.add("Music", QString("track %1").arg(state.cd_track));
    f.add("Ambient light", QString("%1  %2  %3 of 255").arg(state.ambient_red).arg(state.ambient_green).arg(state.ambient_blue));
    f.add("Objects", state.objects.size());
    f.add("Areas", QString("%1, light areas %2").arg(state.areas.size()).arg(state.area_lights.size()));
    f.add("Point lights", state.lights.size());
    f.add("Way points", state.paths.size());
    f.add("Loaded", QString("%1 pictures, %2 sounds").arg(state.pictures.size()).arg(state.sounds.size()));
}

QString raw_listing(const ScriptModule& module) {
    std::string out;
    for (size_t i = 0; i < module.strings.size(); ++i) if (module.strings[i]) out += std::format("string {:<4} \"{}\"\n", i, *module.strings[i]);
    std::vector<Instruction> code;
    for (const auto& [number, words] : module.procedures) {
        std::string error;
        out += std::format("\nprocedure {}   ({} words)\n", number, words.size());
        if (!decode_procedure(words, code, error)) out += "  damaged: " + error + '\n';
        for (const Instruction& i : code) {
            out += std::format("  {:04}  line {:<5} {:3} {:<18}", i.position, i.line, i.op, operation(i.op).name);
            for (size_t a = 0; a < i.args.size(); ++a) {
                const bool jump = (i.op == op_if && a == 3) || ((i.op == op_jump || i.op == op_goto) && a == 0);
                if (i.op == op_if && a == 1 && i.args[a] >= 1 && i.args[a] <= 6) { static constexpr std::string_view compare[] = {"<", ">", "==", "!=", "<=", ">="}; out += std::format(" {}", compare[i.args[a] - 1]); continue; }
                const std::string name = variable_name(i.args[a]);
                out += jump ? std::format(" -> {:04}", i.args[a]) : ' ' + (name.empty() ? std::to_string(int16_t(i.args[a])) : name);
            }
            out += '\n';
        }
    }
    return text(out);
}

namespace {
Facts sprite_facts(const Sprite& s) {
    Facts f;
    f.group("Animation");
    f.add("Version", s.version);
    f.add("Directions", s.directions == s.stored_directions ? QString::number(s.directions) : QString("%1, stored as %2").arg(s.directions).arg(s.stored_directions));
    f.add("Frames", QString("%1 per direction").arg(s.frame_count));
    f.add("Length", QString("%1 s").arg(s.frame_count / 14.4, 0, 'f', 2));
    f.add("Pictures", s.pictures.size());
    f.add("Shadows", s.shadows.size());
    f.add("Palette", s.palette ? "256 colours" : "none");
    return f;
}
void append(Facts& to, const Facts& more) { to.insert(to.end(), more.begin(), more.end()); }

QString level_text(const LevelData& data) {
    std::string out;
    for (const ObjectHandle& h : data.level.handles) {
        out += std::format("handle {}  script {}{}\n", h.id, h.script, h.persistent ? "  persistent" : "");
        for (const Action& a : h.actions) {
            if (a.kind == Action::Kind::file) out += std::format("    action {:<3} {}\n", a.id, a.sprite);
            else if (a.kind == Action::Kind::reversed) out += std::format("    action {:<3} action {} backwards\n", a.id, a.source);
            else out += std::format("    action {:<3} action {}, from frame {}, {}\n", a.id, a.source, a.first_frame, a.count < 0 ? "all frames" : std::format("{} frames", a.count));
        }
        for (const EventHandler& e : h.events) out += std::format("    event {:<4} {}procedure {}\n", e.event, e.global ? "global " : "", e.procedure);
    }
    out += '\n';
    for (const Placement& o : data.level.objects)
        out += std::format("object {:<5} handle {:<4} at {}, {}, {}  direction {}  action {}\n", o.index ? std::to_string(*o.index) : "free", o.handle, o.x, o.y, o.z, o.direction, o.action);
    return text(out);
}
} // namespace

Description describe(const Library& library, const Resource& resource) {
    Description d;
    Facts& f = d.facts;
    const std::string path = normalise_name(resource.path);
    f.group("File");
    f.add("Name", file_name(path));
    f.add("Path", resource.path);
    f.add("Type", type_description(resource.type));
    f.add("Size", human_size(resource.size));
    f.add("Where", QString(resource.archive >= 0 ? "in %1" : "loose file %1").arg(QString::fromStdString(library.location(resource))));
    std::string error;
    std::vector<std::string> notes;
    const bool large = resource.type == ResourceType::sound || resource.type == ResourceType::movie || resource.type == ResourceType::program || resource.type == ResourceType::other;
    if (large) { if (resource.type == ResourceType::program || resource.type == ResourceType::other) f.add("Contents", "not decoded, see the bytes"); return d; }
    const auto problem = check_resource(library.files, resource, notes);
    f.add("Check", problem ? "damaged: " + text(*problem) : "in order");
    for (const auto& note : notes) f.add("Note", note);
    const Bytes data = library.files.read(resource.path).value_or(Bytes{});
    if (const auto picture = picture_of(library.files, resource, error)) d.picture = to_qimage(*picture);
    error.clear();
    switch (resource.type) {
    case ResourceType::picture:
        if (const auto tga = parse_tga(data, error)) {
            f.group("Picture");
            f.add("Pixels", QString("%1 x %2, 15-bit colour").arg(tga->width).arg(tga->height));
            f.add("Origin", QString("%1, %2").arg(tga->origin_x).arg(tga->origin_y));
            f.add("Packed", tga->packed ? "yes" : "no");
            f.add("Transparent", tga->has_key() ? "has a key colour" : "no");
        }
        break;
    case ResourceType::sprite_picture:
        if (const auto p = parse_rle(data, error)) {
            f.group("Picture");
            f.add("Pixels", QString("%1 x %2").arg(p->width).arg(p->height));
            f.add("Origin", QString("%1, %2").arg(p->origin_x).arg(p->origin_y));
            f.add("Coding", coding_name(p->coding));
        }
        break;
    case ResourceType::font:
        if (const auto font = path.ends_with(".yaf") ? parse_yaf(data, error) : parse_fnt(data, error)) {
            f.group("Font");
            f.add("Height", QString("%1 pixels").arg(font->height));
            f.add("Strip", QString("%1 pixels wide, 128 characters").arg(font->strip_width));
        }
        break;
    case ResourceType::sprite:
        if (const auto sprite = parse_gav(data, error)) append(f, sprite_facts(*sprite));
        break;
    case ResourceType::script:
        if (const auto module = parse_script(data, error)) {
            f.group("Script");
            f.add("Procedures", module->procedures.size());
            f.add("Texts", std::ranges::count_if(module->strings, [](const auto& s) { return s.has_value(); }));
            d.content = text(list_script(*module, library.names));
        }
        break;
    case ResourceType::script_text: case ResourceType::text: d.content = text(ByteReader::text(data)); break;
    case ResourceType::level:
        if (const auto level = load_level(library.files, path.substr(0, path.size() - 1) + "txt", error)) {
            add_level_facts(f, *level);
            d.content = level_text(*level);
            std::vector<std::string> problems;
            const Image map = compose_map(library.files, level->level, problems);
            d.picture = to_qimage(map);
            if (!d.picture.isNull()) d.picture = d.picture.scaled(1200, 1200, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            for (const auto& p : problems) f.add("Problem", p);
        }
        break;
    case ResourceType::areas:
        if (const auto file = parse_arm(data, error)) {
            f.group("Areas");
            f.add("Areas", file->areas.size());
            f.add("Way points", file->paths.size());
            QStringList lines;
            for (size_t i = 0; i < file->areas.size(); ++i) lines << area_line(file->areas[i], i);
            lines << QString();
            for (size_t i = 0; i < file->paths.size(); ++i) {
                const PathPoint& p = file->paths[i];
                QStringList links;
                for (const auto link : p.links) links << QString::number(link);
                lines << QString("way point %1 at %2, %3, %4 to %5").arg(i).arg(p.x).arg(p.y).arg(p.z).arg(links.join(", "));
            }
            d.content = lines.join('\n');
        }
        break;
    case ResourceType::level_size:
        if (data.size() == 4) f.add("Memory", human_size(uint32_t(data[0]) | uint32_t(data[1]) << 8 | uint32_t(data[2]) << 16 | uint32_t(data[3]) << 24));
        break;
    case ResourceType::level_state:
        if (const auto state = parse_level_state(data, error)) add_state_facts(f, *state);
        break;
    case ResourceType::saved_game:
        if (const auto game = parse_saved_game(data, error)) {
            f.group("Saved game");
            f.add("Name", game->name);
            f.add("Level", game->level_path);
            add_state_facts(f, game->state);
        }
        break;
    default: break;
    }
    if (!error.empty() && !problem) f.add("Problem", error);
    return d;
}
} // namespace ijh::inspector
