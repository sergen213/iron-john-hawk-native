#include "inspector/scene.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <ranges>
#include <set>

namespace ijh::inspector {
using namespace formats;

QImage to_qimage(const Image& image) {
    if (image.rgba.empty()) return {};
    return QImage(reinterpret_cast<const uchar*>(image.rgba.data()), image.width, image.height, qsizetype(image.width) * 4, QImage::Format_RGBA8888)
        .convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

Pyramid::Pyramid(QImage full) {
    if (full.isNull()) return;
    levels_.push_back(std::move(full));
    while (levels_.size() < 5 && std::min(levels_.back().width(), levels_.back().height()) >= 256)
        levels_.push_back(levels_.back().scaled(levels_.back().size() / 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(levels_[0].format()));
}
void Pyramid::draw(QPainter& painter, const QRectF& part, double zoom) const {
    if (empty()) return;
    size_t level = 0;
    while (level + 1 < levels_.size() && zoom * double(1 << (level + 1)) <= 1.01) ++level;
    const QImage& image = levels_[level];
    const double sx = double(image.width()) / levels_[0].width(), sy = double(image.height()) / levels_[0].height();
    // Whole source pixels: otherwise the edges of the visible part would shift the picture by fractions.
    const QRect source = QRectF(part.x() * sx, part.y() * sy, part.width() * sx, part.height() * sy).toAlignedRect().adjusted(-1, -1, 1, 1) & image.rect();
    painter.setRenderHint(QPainter::SmoothPixmapTransform, zoom < 1);
    painter.drawImage(QRectF(source.x() / sx, source.y() / sy, source.width() / sx, source.height() / sy), image, source);
}

std::optional<Frame> make_frame(const Sprite& sprite, int direction, int index, std::string& error) {
    const auto body = compose_frame(sprite, direction, index, false, error);
    if (!body) return std::nullopt;
    Frame frame{to_qimage(body->image), {}, {-body->origin_x, -body->origin_y}, {}};
    if (const auto at = size_t(direction * sprite.frame_count + index); at < sprite.shadow_refs.size())
        if (const ShadowRef& ref = sprite.shadow_refs[at]; ref.picture >= 0) {
            const SpritePicture& picture = sprite.shadows[size_t(ref.picture)];
            const auto shadow = to_image(picture, nullptr, error);
            if (!shadow) return std::nullopt;
            frame.shadow = to_qimage(*shadow);
            frame.shadow_at = {-ref.x - picture.origin_x, -ref.y - picture.origin_y};
        }
    return frame;
}
const FramePart* body_of(const SpriteFrame& frame) {
    const auto found = std::ranges::find(frame.parts, FramePart::Kind::body, &FramePart::kind);
    return found == frame.parts.end() ? nullptr : &*found;
}

bool contains(const Area& area, int x, int y) { // 0x40e20c: the borders of the bounds do not belong to it
    if (x <= area.left || x >= area.right || y <= area.top_y || y >= area.bottom_y) return false;
    bool inside = false;
    for (size_t i = 0; i < area.points.size(); ++i) {
        const Point a = area.points[i], b = area.points[(i + 1) % area.points.size()];
        if ((x < a.x) != (x < b.x) && y > a.y + double(x - a.x) * (b.y - a.y) / (b.x - a.x)) inside = !inside;
    }
    return inside;
}
bool hides(const Area& area, int x, int y, int z) { // 0x40e004 and 0x40dea4
    if (area.kind != Area::Kind::solid || !area.mask.kind || z >= area.top || y > area.bottom_y || area.points.empty()) return false;
    if (y <= area.top_y) return true;
    const Point *left = &area.points[0], *right = left;
    for (size_t i = 0; i < area.points.size(); ++i) {
        const Point &a = area.points[i], &b = area.points[(i + 1) % area.points.size()];
        if (a.x < left->x) left = &a;
        if (a.x > right->x) right = &a;
        if (a.x < b.x && a.x <= x && x < b.x && y <= a.y + double(x - a.x) * (b.y - a.y) / (b.x - a.x)) return true; // behind a back side
    }
    return x < left->x ? y <= left->y : x >= right->x && y <= right->y;
}
int floor_at(const std::vector<Area>& areas, int x, int y, int z) { // 0x410130
    int floor = 0;
    for (const Area& area : areas)
        if (area.kind == Area::Kind::solid && area.top > floor && area.top <= z && contains(area, x, y)) floor = area.top;
    return floor;
}

namespace {
uint32_t distance(int dx, int dy, int dz) { // 0x40e140, the program's estimate
    const auto a = uint32_t(std::abs(dx)), b = uint32_t(std::abs(dy)), c = uint32_t(std::abs(dz));
    const uint32_t flat = a + b - (std::min(a, b) >> 1);
    return c + flat - (std::min(flat, c) >> 1);
}
uint8_t byte_of(double share) { return uint8_t(std::clamp(share * 255, 0.0, 255.0)); }
} // namespace

Rgb light_at(const std::vector<Area>& areas, const std::vector<Light>& lights, Rgb ambient, Rgb own, int x, int y, int z, int height) { // 0x410130
    for (const Area& area : areas)
        if (area.kind == Area::Kind::light && z <= area.top && area.bottom <= z + height && contains(area, x, y)) { ambient = {area.red, area.green, area.blue}; break; }
    std::array<uint32_t, 3> dark;
    for (size_t c = 0; c < 3; ++c) dark[c] = (255u - own[c]) * (255u - ambient[c]);
    for (const Light& light : lights) {
        const uint32_t d = distance(x - light.x, y - light.y, z - light.z), range = uint32_t(std::max(light.range, 0));
        if (d > range * 5 || !range) continue;
        for (size_t c = 0; c < 3; ++c) dark[c] = dark[c] * (255 - light.rgb[c] * range / (d + range)) >> 8;
    }
    Rgb result;
    for (size_t c = 0; c < 3; ++c) result[c] = uint8_t(255 - (dark[c] >> 8));
    return result;
}
std::vector<Light> lights_of(const Level& level) {
    std::vector<Light> lights;
    for (const PointLight& p : level.lights) lights.push_back({p.x, p.y, p.z, {byte_of(p.red), byte_of(p.green), byte_of(p.blue)}, p.range});
    return lights;
}

namespace {
int operation_number(std::string_view name) {
    for (int i = 0; i < operation_count; ++i) if (operation(i).name == name) return i;
    return -1;
}

class SceneBuilder {
public:
    SceneBuilder(const Library& library, Scene& scene) : library_(library), scene_(scene), runs_(scene.data.areas.size()) {}

    void add(SceneObject object, double frame) {
        const Level& level = scene_.data.level;
        const ObjectHandle* handle = level.handle(object.handle);
        if (!handle) { scene_.problems.push_back(std::format("object {}: handle {} does not exist", object.index, object.handle)); return; }
        const std::string script = normalise_name(handle->script);
        const size_t from = script.rfind('\\') + 1, to = script.rfind('.');
        object.name = script.empty() ? QString("handle %1").arg(handle->id) : text(std::string_view(script).substr(from, to > from ? to - from : std::string::npos)).toUpper();
        if (!object.radius) if (const auto [radius, height] = scripted_body(*handle); radius) { object.radius = radius; object.height = height; object.body_from_script = true; }
        object.floor = floor_at(scene_.data.areas, object.x, object.y, object.z);
        if (const auto action = resolve_action(*handle, object.action)) {
            object.sprite = normalise_name(action->sprite);
            auto [entry, added] = sprites_.try_emplace(object.sprite);
            std::string error;
            if (added && !(entry->second = load_sprite(library_.files, action->sprite, error))) scene_.problems.push_back(error);
            if (entry->second && entry->second->frame_count > 0) draw(object, *entry->second, *action, *handle, frame);
        }
        scene_.objects.push_back(std::move(object));
    }

private:
    // Characters such as the hero have no size in their animations. The procedure for the event "create" sets Radius and Height.
    std::pair<int, int> scripted_body(const ObjectHandle& handle) {
        const auto [entry, added] = bodies_.try_emplace(handle.id);
        if (!added) return entry->second;
        const auto create = std::ranges::find(handle.events, 0, &EventHandler::event);
        std::string error;
        if (create == handle.events.end() || create->global) return entry->second;
        const auto module = load_script(library_.files, handle.script, error);
        std::vector<Instruction> code;
        if (!module || !module->procedures.contains(create->procedure) || !decode_procedure(module->procedures.at(create->procedure), code, error)) return entry->second;
        static const int move = operation_number("MOVE");
        for (const Instruction& i : code | std::views::reverse) { // the first one counts, later ones depend on the state
            if (i.op != move || i.args.size() != 2 || i.args[1] >= 20000) continue;
            const std::string name = variable_name(i.args[0]);
            if (name == "Radius") entry->second.first = i.args[1];
            if (name == "Height") entry->second.second = i.args[1];
        }
        return entry->second;
    }
    void draw(SceneObject& object, const Sprite& sprite, const ActionFrames& action, const ObjectHandle& handle, double frame) {
        const int direction = object.direction >= 0 && object.direction < sprite.directions ? object.direction : 0;
        const int last = action.count < 0 ? sprite.frame_count - 1 : action.first + action.count - 1;
        object.frame = std::clamp(action.reversed ? last - int(frame) : action.first + int(frame), 0, sprite.frame_count - 1);
        std::string error;
        auto picture = make_frame(sprite, direction, object.frame, error);
        if (!picture) { scene_.problems.push_back(object.sprite + ": " + error); return; }
        if (const FramePart* body = body_of(sprite.frame(direction, object.frame)); body && (!object.radius || object.body_from_script)) { object.radius = body->radius; object.height = body->height; object.body_from_script = false; }
        object.picture = std::move(*picture);
        object.picture.body_at += object.foot();
        object.picture.shadow_at += QPoint(object.x + handle.shadow_x, object.y + handle.shadow_y - 1 - object.floor);
        object.body_cut = cut(object.picture.body, object.picture.body_at, object.x, object.y, object.z);
        object.shadow_cut = cut(object.picture.shadow, object.picture.shadow_at, object.x, object.y, object.floor);
    }
    QImage cut(const QImage& image, QPoint at, int x, int y, int z) {
        QImage result;
        if (image.isNull()) return result;
        for (size_t i = 0; i < scene_.data.areas.size(); ++i) {
            const Area& area = scene_.data.areas[i];
            const auto& m = area.mask;
            if (!hides(area, x, y, z) || m.right < at.x() || m.left >= at.x() + image.width() || m.bottom < at.y() || m.top >= at.y() + image.height()) continue;
            if (!runs_[i]) { runs_[i].emplace(); decode_mask(m, *runs_[i]); }
            for (const MaskRun& run : *runs_[i]) {
                const int row = run.y - at.y(), first = std::max(run.x - at.x(), 0), end = std::min(run.x + run.count - at.x(), image.width());
                if (row < 0 || row >= image.height() || first >= end) continue;
                if (result.isNull()) result = image.copy();
                std::fill_n(reinterpret_cast<uint32_t*>(result.scanLine(row)) + first, end - first, 0u);
            }
        }
        return result;
    }
    const Library& library_;
    Scene& scene_;
    std::map<std::string, std::optional<Sprite>> sprites_;
    std::map<int, std::pair<int, int>> bodies_; // by handle
    std::vector<std::optional<std::vector<MaskRun>>> runs_; // by area
};

// Exits: NEWLEVEL stands inside of `IF v == number`, and v was filled by GETAREAID with the id of the area that the hero touches.
// Entrances: the same with the variable PrevLevelExit, which holds that id in the next level, and MOVEs to the hero's position.
void find_doors(const Library& library, Scene& scene) {
    static const int get_area_id = operation_number("GETAREAID"), move = operation_number("MOVE");
    std::set<std::string> done;
    std::vector<std::string> scripts;
    if (!scene.data.level.script.empty()) scripts.push_back(scene.data.level.script);
    for (const auto& handle : scene.data.level.handles) if (!handle.script.empty()) scripts.push_back(handle.script);
    for (const std::string& path : scripts) {
        if (!done.insert(normalise_name(path)).second) continue;
        std::string error;
        const auto module = load_script(library.files, path, error);
        if (!module) { scene.problems.push_back(error); continue; }
        const auto references = script_references(*module);
        std::map<int, std::vector<Instruction>> code;
        std::set<uint16_t> area_variables;
        for (const auto& [number, words] : module->procedures) {
            if (!decode_procedure(words, code[number], error)) continue;
            for (const Instruction& i : code[number]) if (i.op == get_area_id && !i.args.empty()) area_variables.insert(i.args[0]);
        }
        for (const auto& [number, list] : code) {
            const auto tests = [&](size_t position, auto&& accept) { // innermost first
                const Instruction* best = nullptr;
                for (const Instruction& i : list)
                    if (i.op == op_if && i.args.size() == 4 && i.args[1] == 3 && i.position < position && position < i.args[3] && accept(i.args[0])) best = &i;
                return best;
            };
            std::map<const Instruction*, SceneEntrance> entrances;
            for (const Instruction& i : list) {
                if (i.op == op_newlevel) {
                    const auto ref = std::ranges::find_if(references, [&](const ScriptReference& r) { return r.kind == ScriptReference::Kind::level && r.procedure == number && r.line == i.line; });
                    if (ref == references.end()) continue;
                    SceneExit exit{normalise_name(ref->path), normalise_name(path), number, i.line, 0, {}};
                    if (const auto* test = tests(i.position, [&](uint16_t v) { return area_variables.contains(v); })) {
                        for (size_t a = 0; a < scene.data.areas.size(); ++a)
                            if (scene.data.areas[a].id == test->args[2] && scene.data.areas[a].kind != Area::Kind::light) exit.areas.push_back(a);
                        if (!exit.areas.empty()) exit.area_id = test->args[2];
                    }
                    scene.exits.push_back(std::move(exit));
                } else if (i.op == move && i.args.size() == 2 && i.args[1] < 20000) {
                    const std::string name = variable_name(i.args[0]);
                    if (name != "TgtX" && name != "TgtY" && name != "TgtZ") continue;
                    const auto* test = tests(i.position, [&](uint16_t v) { const auto n = library.names.variables.find(v); return n != library.names.variables.end() && same_nocase(n->second, "PrevLevelExit"); });
                    if (!test) continue;
                    auto& e = entrances[test];
                    e.code = test->args[2]; e.script = normalise_name(path); e.line = test->line;
                    (name == "TgtX" ? e.x : name == "TgtY" ? e.y : e.z) = i.args[1];
                }
            }
            for (auto& [test, entrance] : entrances) scene.entrances.push_back(std::move(entrance));
        }
    }
}

std::shared_ptr<Scene> begin(const Library& library, std::string_view level, std::string& error) {
    auto data = load_level(library.files, level, error);
    if (!data) return nullptr;
    auto scene = std::make_shared<Scene>();
    scene->data = std::move(*data);
    Image map = compose_map(library.files, scene->data.level, scene->problems);
    scene->map = Pyramid(to_qimage(map).convertToFormat(QImage::Format_RGB32));
    if (const LevelMap* m = scene->data.level.map(0)) scene->edges = map_edges(*m);
    scene->ambient = {byte_of(scene->data.level.ambient_red), byte_of(scene->data.level.ambient_green), byte_of(scene->data.level.ambient_blue)};
    find_doors(library, *scene);
    return scene;
}
void finish(Scene& scene) { std::ranges::stable_sort(scene.objects, {}, &SceneObject::y); } // what is further down on the floor is in front
} // namespace

std::shared_ptr<const Scene> load_scene(const Library& library, std::string_view level, std::string& error) {
    auto scene = begin(library, level, error);
    if (!scene) return nullptr;
    SceneBuilder builder(library, *scene);
    for (int index = 0; const Placement& p : scene->data.level.objects) {
        SceneObject object;
        object.index = index++;
        object.handle = p.handle; object.action = p.action; object.direction = p.direction;
        object.x = p.x; object.y = p.y; object.z = p.z;
        object.own = {byte_of(p.red), byte_of(p.green), byte_of(p.blue)};
        builder.add(std::move(object), p.frame);
    }
    finish(*scene);
    return scene;
}
std::shared_ptr<const Scene> load_scene(const Library& library, std::string_view level, const LevelState& state, std::string& error) {
    auto scene = begin(library, level, error);
    if (!scene) return nullptr;
    scene->data.areas.clear();
    for (const SavedArea& a : state.areas) if (a.enabled) scene->data.areas.push_back(a.area);
    for (const SavedArea& a : state.area_lights) if (a.enabled) { scene->data.areas.push_back(a.area); scene->data.areas.back().kind = Area::Kind::light; }
    scene->data.level.lights = state.lights;
    scene->data.paths = state.paths;
    scene->ambient = {state.ambient_red, state.ambient_green, state.ambient_blue};
    for (SceneExit& exit : scene->exits) { // the numbers of the areas have changed
        exit.areas.clear();
        for (size_t a = 0; a < scene->data.areas.size(); ++a) if (exit.area_id && scene->data.areas[a].id == exit.area_id) exit.areas.push_back(a);
    }
    SceneBuilder builder(library, *scene);
    for (const SavedObject& o : state.objects) {
        SceneObject object;
        object.index = o.index;
        object.handle = o.handle; object.action = o.action; object.direction = o.direction;
        object.x = int(std::lround(o.x)); object.y = int(std::lround(o.y)); object.z = int(std::lround(o.z));
        object.radius = o.radius; object.height = o.height;
        builder.add(std::move(object), o.frame);
    }
    finish(*scene);
    return scene;
}

Surface make_surface(const Scene& scene, const std::atomic<bool>& stop) {
    constexpr int step = Surface::step;
    Surface s;
    s.width = (scene.map.size().width() + step - 1) / step;
    s.height = (scene.map.size().height() + step - 1) / step;
    s.points.resize(size_t(std::max(s.width, 0)) * size_t(std::max(s.height, 0)));
    for (int y = 0; y < s.height; ++y)
        for (int x = 0; x < s.width; ++x) s.points[size_t(y) * size_t(s.width) + size_t(x)].y = int16_t(y * step);
    std::vector<MaskRun> runs;
    for (size_t i = 0; i < scene.data.areas.size() && !stop; ++i) {
        const Area& area = scene.data.areas[i];
        if (area.kind != Area::Kind::solid || !area.mask.kind || !decode_mask(area.mask, runs)) continue;
        for (const MaskRun& run : runs) {
            if (run.y % step || run.y < 0 || run.y / step >= s.height) continue;
            for (int x = (std::max(run.x, 0) + step - 1) / step * step; x < run.x + run.count && x / step < s.width; x += step) {
                int floor = run.y + area.top, z = area.top;
                if (!contains(area, x, floor)) { // not the upper side, so the front
                    double front = area.top_y;
                    for (size_t k = 0; k < area.points.size(); ++k) {
                        const Point a = area.points[k], b = area.points[(k + 1) % area.points.size()];
                        if (a.x != b.x && std::min(a.x, b.x) <= x && x <= std::max(a.x, b.x)) front = std::max(front, a.y + double(x - a.x) * (b.y - a.y) / (b.x - a.x));
                    }
                    z = std::clamp(int(front) - run.y, area.bottom, area.top);
                    floor = run.y + z;
                }
                Surface::Point& p = s.points[size_t(run.y / step) * size_t(s.width) + size_t(x / step)];
                if (p.area < 0 || floor > p.y || (floor == p.y && z > p.z)) p = {int16_t(floor), int16_t(z), int16_t(i)};
            }
        }
    }
    return s;
}
QColor height_color(double share) {
    static constexpr double stops[][3] = {{48, 60, 120}, {40, 130, 150}, {80, 175, 95}, {225, 195, 75}, {215, 90, 60}, {250, 240, 235}};
    const double at = std::clamp(share, 0.0, 1.0) * (std::size(stops) - 1);
    const size_t i = std::min(size_t(at), std::size(stops) - 2);
    const double t = at - double(i);
    const auto mix = [&](size_t c) { return int(stops[i][c] + (stops[i + 1][c] - stops[i][c]) * t); };
    return QColor(mix(0), mix(1), mix(2));
}
namespace {
template <class Color> QImage picture(const Surface& s, Color color) {
    if (s.points.empty()) return {};
    QImage image(s.width, s.height, QImage::Format_RGB32);
    for (int y = 0; y < s.height; ++y) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < s.width; ++x) line[x] = color(x * Surface::step, s.points[size_t(y) * size_t(s.width) + size_t(x)]);
    }
    return image;
}
} // namespace
QImage height_picture(const Surface& s) {
    int top = 1;
    for (const auto& p : s.points) top = std::max(top, int(p.z));
    std::vector<QRgb> colors;
    for (int z = 0; z <= top; ++z) colors.push_back(height_color(double(z) / top).rgb());
    return picture(s, [&](int, const Surface::Point& p) { return colors[size_t(std::max<int>(p.z, 0))]; });
}
QImage depth_picture(const Surface& s) {
    int near = 1;
    for (const auto& p : s.points) near = std::max(near, int(p.y));
    return picture(s, [&](int, const Surface::Point& p) { const int v = std::clamp(p.y * 255 / near, 0, 255); return qRgb(v, v, v); });
}
QImage light_picture(const Surface& s, const Scene& scene, const std::vector<Light>& extra) {
    auto lights = lights_of(scene.data.level);
    lights.insert(lights.end(), extra.begin(), extra.end());
    std::vector<Area> areas; // only these matter
    for (const Area& area : scene.data.areas) if (area.kind == Area::Kind::light) { areas.push_back(area); areas.back().mask = {}; }
    constexpr int height = 90; // about the size of a man
    return picture(s, [&](int x, const Surface::Point& p) { const Rgb c = light_at(areas, lights, scene.ambient, {}, x, p.y, p.z, height); return qRgb(c[0], c[1], c[2]); });
}

QImage mask_picture(const Scene& scene, const std::atomic<bool>& stop) {
    QImage image(scene.map.size(), QImage::Format_ARGB32_Premultiplied);
    if (image.isNull()) return image;
    image.fill(0);
    std::vector<MaskRun> runs;
    for (size_t i = 0; i < scene.data.areas.size() && !stop; ++i) {
        if (!scene.data.areas[i].mask.kind || !decode_mask(scene.data.areas[i].mask, runs)) continue;
        const QRgb color = qPremultiply(QColor::fromHsv(int(i * 47 % 360), 200, 255, 130).rgba());
        for (const MaskRun& run : runs) {
            const int first = std::max(run.x, 0), end = std::min(run.x + run.count, image.width());
            if (run.y >= 0 && run.y < image.height() && first < end) std::fill_n(reinterpret_cast<QRgb*>(image.scanLine(run.y)) + first, end - first, color);
        }
    }
    return image;
}

Glow make_glow(const Scene& scene, const Light& light, double gain) {
    Glow glow;
    if (scene.map.empty() || light.range <= 0) return glow;
    const int reach = light.range * 5, cx = light.x, cy = light.y - light.z;
    glow.place = QRect(cx - reach, cy - reach, 2 * reach, 2 * reach) & QRect({0, 0}, scene.map.size());
    if (glow.place.isEmpty()) return glow;
    size_t level = 0;
    while (level < 3 && std::max(glow.place.width(), glow.place.height()) >> level > 1600) ++level;
    const QImage& map = scene.map.image(level);
    const double sx = double(map.width()) / scene.map.size().width(), sy = double(map.height()) / scene.map.size().height();
    const QRect part = QRectF(glow.place.x() * sx, glow.place.y() * sy, glow.place.width() * sx, glow.place.height() * sy).toAlignedRect() & map.rect();
    glow.place = QRectF(part.x() / sx, part.y() / sy, part.width() / sx, part.height() / sy).toAlignedRect();
    glow.image = QImage(part.size(), QImage::Format_RGB32);
    for (int y = 0; y < part.height(); ++y) {
        const auto* from = reinterpret_cast<const QRgb*>(map.constScanLine(part.y() + y)) + part.x();
        auto* to = reinterpret_cast<QRgb*>(glow.image.scanLine(y));
        for (int x = 0; x < part.width(); ++x) {
            const double d = std::hypot((part.x() + x + 0.5) / sx - cx, (part.y() + y + 0.5) / sy - cy);
            const double strength = std::max(light.range / (light.range + d) - 1.0 / 6, 0.0) * 1.2 * gain;
            const auto lit = [&](int c, uint8_t l) { return int(std::min(c * strength * (l + 1) / 256, 255.0)); };
            to[x] = qRgb(lit(qRed(from[x]), light.rgb[0]), lit(qGreen(from[x]), light.rgb[1]), lit(qBlue(from[x]), light.rgb[2]));
        }
    }
    return glow;
}

QImage soften(const QImage& shadow, double radius, int& pad) { // like SceneView::upload_shadow, in twice the resolution
    pad = int(std::ceil(radius * 1.5)) + 1;
    if (shadow.isNull()) return {};
    const int w = (shadow.width() + 2 * pad) * 2, h = (shadow.height() + 2 * pad) * 2, r = std::max(1, int(std::lround(radius)));
    std::vector<float> a(size_t(w) * size_t(h)), b(a.size());
    for (int y = 0; y < shadow.height() * 2; ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(shadow.constScanLine(y / 2));
        for (int x = 0; x < shadow.width() * 2; ++x) a[size_t(y + pad * 2) * size_t(w) + size_t(x + pad * 2)] = qAlpha(line[x / 2]) ? 1.0f : 0.0f;
    }
    const auto box = [r](const float* from, float* to, int n, int step) { // running mean of 2 r + 1 values
        const auto at = [&](int k) { return k >= 0 && k < n ? from[ptrdiff_t(k) * step] : 0.0f; };
        float sum = 0;
        for (int k = -r; k <= r; ++k) sum += at(k);
        for (int k = 0; k < n; ++k) { to[ptrdiff_t(k) * step] = sum / float(2 * r + 1); sum += at(k + r + 1) - at(k - r); }
    };
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < h; ++y) box(&a[size_t(y) * size_t(w)], &b[size_t(y) * size_t(w)], w, 1);
        for (int x = 0; x < w; ++x) box(&b[size_t(x)], &a[size_t(x)], h, w);
    }
    QImage out(w, h, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < h; ++y) {
        auto* line = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < w; ++x) line[x] = qRgba(0, 0, 0, int(std::clamp(a[size_t(y) * size_t(w) + size_t(x)], 0.0f, 1.0f) * 128 + 0.5f));
    }
    return out;
}
QImage tinted(const QImage& image, Rgb light) {
    if (image.isNull() || light == Rgb{255, 255, 255}) return image;
    QImage out = image.copy();
    for (int y = 0; y < out.height(); ++y)
        for (auto *p = reinterpret_cast<QRgb*>(out.scanLine(y)), *end = p + out.width(); p < end; ++p)
            *p = qRgba(qRed(*p) * (light[0] + 1) >> 8, qGreen(*p) * (light[1] + 1) >> 8, qBlue(*p) * (light[2] + 1) >> 8, qAlpha(*p));
    return out;
}
} // namespace ijh::inspector
