#include "inspector/level_view.h"
#include "inspector/describe.h"
#include <cmath>

namespace ijh::inspector {
using namespace formats;
const LayerInfo layer_infos[layer_count] = {
    {"Tiles", "The picture of the map"},
    {"Grid", "Borders and numbers of the tiles"},
    {"Objects", "Animations of the objects as they stand at the start"},
    {"Shadows", "Shadows on the floor below the objects"},
    {"Covering", "Areas with a mask hide what is behind them, like in the game"},
    {"Names", "Script and number of each object"},
    {"Masks", "The parts of the map that can cover objects, a colour for each area"},
    {"Walkable", "Upper sides of solid areas, coloured by height"},
    {"Solid", "Areas that block movement"},
    {"Trigger", "Areas that only scripts notice"},
    {"Light areas", "Areas that replace the ambient light for objects"},
    {"Way points", "Points and links for walking characters"},
    {"Point lights", "Position, range and full reach"},
    {"Start and exits", "Start of the hero, exits, and where he arrives from other levels"},
    {"Camera limits", "The view stays inside of this line"},
    {"Bodies", "Cylinders for collisions"},
    {"Feet", "The point where an object stands, and the way down to the floor"},
};
QRgb area_color(Area::Kind kind) { return kind == Area::Kind::solid ? qRgb(255, 92, 80) : kind == Area::Kind::trigger ? qRgb(90, 230, 110) : qRgb(255, 224, 90); }

namespace {
QPointF on_map(double x, double y, double z) { return {x, y - z}; }
QPolygonF outline(const Area& a, int z) {
    QPolygonF p;
    for (const Point& q : a.points) p << on_map(q.x, q.y, z);
    return p;
}
QRectF bounds(const Area& a) { return QRectF(QPointF(a.left, a.top_y - a.top), QPointF(a.right, a.bottom_y - a.bottom)); }
bool shows(const Area& a, int x, int y) { // the prism covers this point of the map
    if (contains(a, x, y + a.top) || contains(a, x, y + a.bottom)) return true;
    double front = -1e9;
    for (size_t k = 0; k < a.points.size(); ++k) {
        const Point p = a.points[k], q = a.points[(k + 1) % a.points.size()];
        if (p.x != q.x && std::min(p.x, q.x) <= x && x <= std::max(p.x, q.x)) front = std::max(front, p.y + double(x - p.x) * (q.y - p.y) / (q.x - p.x));
    }
    return front - a.top <= y && y <= front - a.bottom;
}
QString place_text(int x, int y, int z) { return QString("%1, %2, height %3").arg(x).arg(y).arg(z); }
QString light_text(Rgb c) { return QString("%1  %2  %3 of 255").arg(c[0]).arg(c[1]).arg(c[2]); }
const SceneObject* hero_of(const Scene& scene, size_t* index = nullptr) {
    const auto found = std::ranges::find(scene.objects, 0, &SceneObject::handle);
    if (found == scene.objects.end()) return nullptr;
    if (index) *index = size_t(found - scene.objects.begin());
    return &*found;
}
} // namespace

QPoint place_of(const Scene& s, const Pick& pick) {
    switch (pick.kind) {
    case Pick::Kind::Object: return s.objects[pick.index].foot();
    case Pick::Kind::Area: return bounds(s.data.areas[pick.index]).center().toPoint();
    case Pick::Kind::Light: { const auto& l = s.data.level.lights[pick.index]; return {l.x, l.y - l.z}; }
    case Pick::Kind::Path: { const auto& p = s.data.paths[pick.index]; return {p.x, p.y - p.z}; }
    case Pick::Kind::Exit: { const auto& e = s.exits[pick.index]; return e.areas.empty() ? QPoint(-1, -1) : bounds(s.data.areas[e.areas[0]]).center().toPoint(); }
    case Pick::Kind::Entrance: { const auto& e = s.entrances[pick.index]; return {e.x, e.y - e.z}; }
    case Pick::Kind::Start: { const auto* h = hero_of(s); return h ? h->foot() : QPoint(-1, -1); }
    case Pick::Kind::None: break;
    }
    return {-1, -1};
}

Facts facts_of(const Scene& s, const Library& library, const Pick& pick) {
    Facts f;
    const auto lights = lights_of(s.data.level);
    switch (pick.kind) {
    case Pick::Kind::None: break;
    case Pick::Kind::Start:
    case Pick::Kind::Object: {
        size_t index = pick.index;
        if (pick.kind == Pick::Kind::Start && !hero_of(s, &index)) return f;
        const SceneObject& o = s.objects[index];
        f.group(o.handle == 0 ? QString("Hero (start position)") : QString("Object %1").arg(o.index));
        f.add("Name", o.name);
        f.add("Place", place_text(o.x, o.y, o.z));
        f.add("On the map", QString("%1, %2").arg(o.foot().x()).arg(o.foot().y()));
        f.add("Direction", QString("%1 %2").arg(o.direction).arg(o.direction >= 0 && o.direction < 8 ? direction_names[o.direction] : ""));
        f.add("Action", o.action);
        f.add("Animation", o.sprite.empty() ? QString("none") : text(o.sprite));
        f.add("Frame", o.frame);
        f.add("Body", o.radius ? QString("radius %1, height %2%3").arg(o.radius).arg(o.height).arg(o.body_from_script ? ", from its script" : "") : QString("none"));
        f.add("Floor below", QString("height %1").arg(o.floor));
        if (!o.sprite.empty()) f.add("Light on it", light_text(light_at(s.data.areas, lights, s.ambient, o.own, o.x, o.y, o.z, o.height)));
        if (o.own != Rgb{}) f.add("Own light", light_text(o.own));
        QStringList covering;
        for (size_t i = 0; i < s.data.areas.size(); ++i) {
            const auto& a = s.data.areas[i];
            if (hides(a, o.x, o.y, o.z) && QRect(QPoint(a.mask.left, a.mask.top), QPoint(a.mask.right, a.mask.bottom)).intersects(o.bounds())) covering << QString::number(i);
        }
        if (!covering.isEmpty()) f.add("Behind areas", covering.join(", "));
        if (const ObjectHandle* h = s.data.level.handle(o.handle)) {
            f.group(QString("Handle %1").arg(h->id));
            f.add("Script", h->script);
            f.add("Stays loaded", h->persistent ? "yes" : "no");
            for (const EventHandler& e : h->events) {
                const auto name = library.names.events.find(e.event);
                f.add(name == library.names.events.end() ? QString("Event %1").arg(e.event) : text(name->second), QString("%1procedure %2").arg(e.global ? "global " : "").arg(e.procedure));
            }
            for (const InitValue& v : h->init) f.add(text(variable_name(v.variable)), v.value);
            for (const Action& a : h->actions) f.add(QString("Action %1").arg(a.id), a.kind == Action::Kind::file ? text(a.sprite) : a.kind == Action::Kind::reversed ? QString("%1 backwards").arg(a.source)
                                                       : QString("part of %1 from frame %2").arg(a.source).arg(a.first_frame));
        }
        break;
    }
    case Pick::Kind::Area: {
        const Area& a = s.data.areas[pick.index];
        f.group(QString("Area %1, %2").arg(pick.index).arg(area_kinds[size_t(a.kind)]));
        f.add("Id for scripts", a.id ? QString::number(a.id) : "none");
        if (a.id == 999) f.add("Meaning", "lifts the hero to its upper side");
        f.add("Heights", QString("%1 to %2").arg(a.bottom).arg(a.top));
        f.add("Across", QString("%1 to %2").arg(a.left).arg(a.right));
        f.add("Down", QString("%1 to %2").arg(a.top_y).arg(a.bottom_y));
        if (a.kind == Area::Kind::light) f.add("Light", light_text({a.red, a.green, a.blue}));
        f.add("Mask", a.mask.kind ? QString("kind %1, %2, %3 to %4, %5").arg(a.mask.kind).arg(a.mask.left).arg(a.mask.top).arg(a.mask.right).arg(a.mask.bottom) : QString("none"));
        for (const auto& e : s.exits) if (std::ranges::find(e.areas, pick.index) != e.areas.end()) f.add("Exit to", e.level);
        f.group(QString("%1 corners").arg(a.points.size()));
        for (size_t i = 0; i < a.points.size(); ++i) f.add(QString::number(i), QString("%1, %2").arg(a.points[i].x).arg(a.points[i].y));
        break;
    }
    case Pick::Kind::Light: {
        const PointLight& l = s.data.level.lights[pick.index];
        f.group(QString("Point light %1").arg(l.index));
        f.add("Place", place_text(l.x, l.y, l.z));
        f.add("Colour", QString("%1  %2  %3").arg(l.red).arg(l.green).arg(l.blue));
        f.add("Range", QString("%1 (half as bright)").arg(l.range));
        f.add("Reach", QString("%1 (no light beyond)").arg(l.range * 5));
        break;
    }
    case Pick::Kind::Path: {
        const PathPoint& p = s.data.paths[pick.index];
        f.group(QString("Way point %1").arg(pick.index));
        f.add("Place", place_text(p.x, p.y, p.z));
        QStringList links;
        for (const auto l : p.links) links << QString::number(l);
        f.add("Links to", links.isEmpty() ? "none" : links.join(", "));
        break;
    }
    case Pick::Kind::Exit: {
        const SceneExit& e = s.exits[pick.index];
        f.group("Exit");
        f.add("Leads to", e.level);
        f.add("Area", e.areas.empty() ? QString("not found from the script") : QString("%1 with id %2").arg(e.areas[0]).arg(e.area_id));
        f.add("Script", e.script);
        f.add("In", QString("procedure %1, line %2").arg(e.procedure).arg(e.line));
        break;
    }
    case Pick::Kind::Entrance: {
        const SceneEntrance& e = s.entrances[pick.index];
        f.group("Entrance");
        f.add("Used after", QString("exit area with id %1").arg(e.code));
        f.add("Place", place_text(e.x, e.y, e.z));
        f.add("Script", e.script);
        f.add("Line", e.line);
        break;
    }
    }
    return f;
}

LevelView::LevelView(QWidget* parent) : PanView(parent) {
    setObjectName("level_view");
    connect(this, &PanView::clicked, this, &LevelView::take_click);
}
void LevelView::set_scene(std::shared_ptr<const Scene> scene, bool keep_view) {
    scene_ = std::move(scene);
    selected_ = {};
    masks_ = {};
    ground_ = Ground::Map;
    ground_picture_ = {};
    last_click_ = {-1e9, -1e9};
    prepare();
    if (!scene_) { set_content({}, false); return; }
    if (scene_->map.empty()) { set_content({}, false); set_message("This level has no map"); return; }
    set_content(QRectF(QPointF(0, 0), QSizeF(scene_->map.size())), keep_view);
}
void LevelView::set_layer(Layer layer, bool on) {
    layers_ = on ? layers_ | 1u << int(layer) : layers_ & ~(1u << int(layer));
    update();
}
void LevelView::set_lighting(Lighting l) { lighting_ = std::move(l); prepare(); update(); }
void LevelView::set_ground(Ground g, QImage picture) { ground_ = g; ground_picture_ = std::move(picture); update(); }
void LevelView::select(Pick pick, bool center) {
    selected_ = pick;
    if (center && scene_) if (const QPoint at = place_of(*scene_, pick); at != QPoint(-1, -1)) center_on(at);
    update();
}
void LevelView::prepare() {
    shaded_.clear();
    glows_.clear();
    if (!scene_) return;
    shaded_.resize(scene_->objects.size());
    auto lights = lights_of(scene_->data.level);
    lights.insert(lights.end(), lighting_.extra.begin(), lighting_.extra.end());
    const bool enhanced = lighting_.enhanced || lighting_.split;
    for (size_t i = 0; i < shaded_.size(); ++i) {
        const SceneObject& o = scene_->objects[i];
        const Rgb light = lighting_.shade_objects ? light_at(scene_->data.areas, lights, scene_->ambient, o.own, o.x, o.y, o.z, o.height) : Rgb{255, 255, 255};
        shaded_[i].body = tinted(o.picture.body, light);
        shaded_[i].body_cut = tinted(o.body_cut, light);
        if (enhanced) shaded_[i].soft = soften(o.picture.shadow, 0.8 + lighting_.softness / 100 * 4, shaded_[i].pad);
    }
    if (enhanced) for (const Light& l : lighting_.extra) glows_.push_back(make_glow(*scene_, l, lighting_.gain));
}

std::vector<LevelView::Place> LevelView::places_at(QPointF map) const {
    std::vector<Place> places;
    if (!scene_) return places;
    const int x = int(std::floor(map.x())), y = int(std::floor(map.y()));
    for (size_t i = 0; i < scene_->data.areas.size(); ++i) {
        const Area& a = scene_->data.areas[i];
        if (a.kind == Area::Kind::solid && contains(a, x, y + a.top)) places.push_back({x, y + a.top, a.top, int(i)});
    }
    std::ranges::sort(places, [](const Place& a, const Place& b) { return a.y > b.y; });
    places.push_back({x, y, 0, -1});
    return places;
}

std::vector<Pick> LevelView::picks_at(QPointF map) const {
    std::vector<Pick> picks;
    if (!scene_) return picks;
    const Scene& s = *scene_;
    const double near = 9 * pixel();
    const auto close = [&](Pick p) { const QPointF d = QPointF(place_of(s, p)) - map; return std::hypot(d.x(), d.y()) <= near; };
    if (layer(Layer::Doors)) {
        for (size_t i = 0; i < s.entrances.size(); ++i) if (const Pick p{Pick::Kind::Entrance, i}; close(p)) picks.push_back(p);
        for (size_t i = 0; i < s.exits.size(); ++i)
            if (const Pick p{Pick::Kind::Exit, i}; close(p) || std::ranges::any_of(s.exits[i].areas, [&](size_t a) { return shows(s.data.areas[a], int(map.x()), int(map.y())); })) picks.push_back(p);
    }
    if (layer(Layer::Lights)) for (size_t i = 0; i < s.data.level.lights.size(); ++i) if (const Pick p{Pick::Kind::Light, i}; close(p)) picks.push_back(p);
    if (layer(Layer::Paths)) for (size_t i = 0; i < s.data.paths.size(); ++i) if (const Pick p{Pick::Kind::Path, i}; close(p)) picks.push_back(p);
    if (layer(Layer::Objects) || layer(Layer::Bodies) || layer(Layer::Feet) || layer(Layer::Names))
        for (size_t i = s.objects.size(); i-- > 0;) {
            const SceneObject& o = s.objects[i];
            const QPoint at = QPointF(std::floor(map.x()), std::floor(map.y())).toPoint() - o.picture.body_at;
            const bool hit = !o.picture.body.isNull() && o.picture.body.rect().contains(at) && qAlpha(o.picture.body.pixel(at));
            if (hit || close({Pick::Kind::Object, i})) picks.push_back({Pick::Kind::Object, i});
        }
    std::vector<size_t> areas;
    for (size_t i = 0; i < s.data.areas.size(); ++i) {
        const Area& a = s.data.areas[i];
        const bool visible = a.kind == Area::Kind::solid ? layer(Layer::Solid) || layer(Layer::Walkable) || layer(Layer::Masks) : a.kind == Area::Kind::trigger ? layer(Layer::Trigger) : layer(Layer::LightAreas);
        if (visible && shows(a, int(std::floor(map.x())), int(std::floor(map.y())))) areas.push_back(i);
    }
    std::ranges::sort(areas, {}, [&](size_t i) { const QRectF b = bounds(s.data.areas[i]); return b.width() * b.height(); }); // the small ones are harder to hit
    for (const size_t i : areas) picks.push_back({Pick::Kind::Area, i});
    return picks;
}
void LevelView::take_click(QPointF map) { // again at the same place: what is behind
    const auto picks = picks_at(map);
    const QPointF moved = map - last_click_;
    click_turn_ = std::hypot(moved.x(), moved.y()) < 3 * pixel() ? click_turn_ + 1 : 0;
    last_click_ = map;
    selected_ = picks.empty() ? Pick{} : picks[click_turn_ % picks.size()];
    update();
    emit picked(selected_, map);
}

void LevelView::paint_prism(QPainter& p, const Area& a, const QColor& color, bool strong) {
    QColor fill = color, weak = color;
    fill.setAlpha(strong ? 90 : 26);
    weak.setAlpha(130);
    QPen top(color, strong ? 2.5 : 1.4), side(weak, 1);
    top.setCosmetic(true);
    side.setCosmetic(true);
    p.setPen(side);
    p.setBrush(Qt::NoBrush);
    if (a.bottom != a.top) {
        p.drawPolygon(outline(a, a.bottom));
        for (const Point& q : a.points) p.drawLine(on_map(q.x, q.y, a.bottom), on_map(q.x, q.y, a.top));
    }
    p.setPen(top);
    p.setBrush(fill);
    p.drawPolygon(outline(a, a.top));
    p.setBrush(Qt::NoBrush);
}

void LevelView::paint_scene(QPainter& p, const QRectF& visible, bool enhanced) {
    const Scene& s = *scene_;
    const QRectF whole(QPointF(0, 0), QSizeF(s.map.size()));
    if (ground_ == Ground::Map && layer(Layer::Tiles)) {
        s.map.draw(p, visible, zoom());
        if (enhanced) {
            p.setCompositionMode(QPainter::CompositionMode_Plus);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            for (const Glow& g : glows_) if (QRectF(g.place).intersects(visible)) p.drawImage(QRectF(g.place), g.image);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        }
    } else if (!ground_picture_.isNull()) {
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(whole, ground_picture_);
    } else p.fillRect(visible, QColor("#101014"));
    p.setRenderHint(QPainter::SmoothPixmapTransform, zoom() < 1);
    if (!layer(Layer::Objects) && !layer(Layer::Shadows)) return;
    const bool cover = layer(Layer::Covering);
    for (size_t i = 0; i < s.objects.size(); ++i) {
        const SceneObject& o = s.objects[i];
        const Shaded& shaded = shaded_[i];
        if (layer(Layer::Shadows) && !o.picture.shadow.isNull()) {
            const QRectF place(QPointF(o.picture.shadow_at), QSizeF(o.picture.shadow.size()));
            if (place.adjusted(-8, -8, 8, 8).intersects(visible)) {
                if (enhanced && !shaded.soft.isNull()) {
                    p.save();
                    p.setRenderHint(QPainter::SmoothPixmapTransform);
                    p.setOpacity(lighting_.opacity / 100);
                    p.drawImage(place.adjusted(-shaded.pad, -shaded.pad, shaded.pad, shaded.pad), shaded.soft);
                    p.restore();
                } else p.drawImage(place.topLeft(), cover && !o.shadow_cut.isNull() ? o.shadow_cut : o.picture.shadow);
            }
        }
        if (layer(Layer::Objects) && !shaded.body.isNull() && QRectF(o.bounds()).intersects(visible)) p.drawImage(QPointF(o.picture.body_at), cover && !shaded.body_cut.isNull() ? shaded.body_cut : shaded.body);
    }
}

void LevelView::paint_content(QPainter& p, const QRectF& visible) {
    const Scene& s = *scene_;
    if (lighting_.split) {
        const double middle = std::clamp(to_content({width() / 2.0, 0}).x(), visible.left(), visible.right());
        for (const bool enhanced : {false, true}) {
            QRectF part = visible;
            enhanced ? part.setLeft(middle) : part.setRight(middle);
            if (part.isEmpty()) continue;
            p.save();
            p.setClipRect(part);
            paint_scene(p, part, enhanced);
            p.restore();
        }
    } else paint_scene(p, visible, lighting_.enhanced);
    if (layer(Layer::Masks) && !masks_.empty()) masks_.draw(p, visible, zoom());

    p.setRenderHint(QPainter::Antialiasing);
    const auto pen = [](QColor c, double w, Qt::PenStyle style = Qt::SolidLine) { QPen q(c, w, style); q.setCosmetic(true); return q; };
    if (layer(Layer::Walkable)) {
        std::vector<const Area*> tops;
        int highest = 1;
        for (const Area& a : s.data.areas) if (a.kind == Area::Kind::solid) { tops.push_back(&a); highest = std::max(highest, a.top); }
        std::ranges::sort(tops, {}, &Area::top);
        for (const Area* a : tops) {
            QColor c = height_color(double(a->top) / highest);
            p.setPen(pen(c.lighter(130), 1));
            c.setAlpha(120);
            p.setBrush(c);
            p.drawPolygon(outline(*a, a->top));
        }
    }
    p.setBrush(Qt::NoBrush);
    for (const Area& a : s.data.areas) {
        const Layer l = a.kind == Area::Kind::solid ? Layer::Solid : a.kind == Area::Kind::trigger ? Layer::Trigger : Layer::LightAreas;
        if (layer(l) && bounds(a).adjusted(-2, -2, 2, 2).intersects(visible)) paint_prism(p, a, QColor(area_color(a.kind)), false);
    }
    if (layer(Layer::Grid)) if (const LevelMap* m = s.data.level.map(0)) {
        p.setPen(pen(QColor(255, 255, 255, 150), 1));
        for (int x = 0; x <= m->width; ++x) p.drawLine(QPointF(x * m->tile_width, 0), QPointF(x * m->tile_width, m->pixel_height()));
        for (int y = 0; y <= m->height; ++y) p.drawLine(QPointF(0, y * m->tile_height), QPointF(m->pixel_width(), y * m->tile_height));
    }
    if (layer(Layer::Edges)) {
        p.setPen(pen(QColor("#ff4fd8"), 3));
        for (const MapEdge& e : s.edges) {
            const bool upright = e.side == MapEdge::Side::left || e.side == MapEdge::Side::right;
            p.drawLine(upright ? QPointF(e.at, e.from) : QPointF(e.from, e.at), upright ? QPointF(e.at, e.to) : QPointF(e.to, e.at));
        }
    }
    if (layer(Layer::Paths)) {
        p.setPen(pen(QColor(90, 210, 255, 190), 1.3));
        for (size_t i = 0; i < s.data.paths.size(); ++i)
            for (const uint16_t link : s.data.paths[i].links)
                if (link > i && link < s.data.paths.size()) p.drawLine(on_map(s.data.paths[i].x, s.data.paths[i].y, s.data.paths[i].z), on_map(s.data.paths[link].x, s.data.paths[link].y, s.data.paths[link].z));
        p.setPen(pen(QColor("#0b2530"), 1));
        p.setBrush(QColor("#5ad2ff"));
        for (const PathPoint& q : s.data.paths) p.drawEllipse(on_map(q.x, q.y, q.z), 4 * pixel(), 4 * pixel());
        p.setBrush(Qt::NoBrush);
    }
    if (layer(Layer::Lights)) {
        const auto draw = [&](QPointF at, int range, QColor c, bool test) {
            p.setPen(pen(c, test ? 2 : 1.4));
            p.drawEllipse(at, range, range);
            p.setPen(pen(c, 1, Qt::DashLine));
            p.drawEllipse(at, range * 5, range * 5);
            p.setPen(pen(Qt::black, 1));
            p.setBrush(c);
            p.drawEllipse(at, 6 * pixel(), 6 * pixel());
            p.setBrush(Qt::NoBrush);
        };
        for (const Light& l : lights_of(s.data.level)) draw(on_map(l.x, l.y, l.z), l.range, QColor(std::max<int>(l.rgb[0], 60), std::max<int>(l.rgb[1], 60), std::max<int>(l.rgb[2], 60)), false);
        for (const Light& l : lighting_.extra) draw(on_map(l.x, l.y, l.z), l.range, QColor("#ff9d2e"), true);
    }
    if (layer(Layer::Bodies))
        for (const SceneObject& o : s.objects) {
            if (!o.radius) continue;
            const QPointF at(o.foot());
            p.setPen(pen(QColor("#3ddc84"), 1.4));
            p.drawEllipse(at, o.radius, o.radius);
            p.setPen(pen(QColor("#3ddc84"), 1, Qt::DashLine));
            p.drawEllipse(at - QPointF(0, o.height), o.radius, o.radius);
            for (const int side : {-o.radius, o.radius}) p.drawLine(at + QPointF(side, 0), at + QPointF(side, -o.height));
        }
    if (layer(Layer::Feet))
        for (const SceneObject& o : s.objects) {
            const QPointF at(o.foot()), floor = on_map(o.x, o.y, o.floor);
            const double r = 5 * pixel();
            p.setPen(pen(QColor("#ffcf40"), 1, Qt::DashLine));
            p.drawLine(at, floor);
            p.setPen(pen(QColor("#ffcf40"), 2));
            p.drawLine(at - QPointF(r, 0), at + QPointF(r, 0));
            p.drawLine(at - QPointF(0, r), at + QPointF(0, r));
        }
    if (layer(Layer::Doors))
        for (const SceneExit& e : s.exits) for (const size_t a : e.areas) paint_prism(p, s.data.areas[a], QColor("#ff9d2e"), true);

    if (selected_.kind == Pick::Kind::None) return;
    p.setPen(pen(Qt::white, 2.5));
    if (selected_.kind == Pick::Kind::Area) paint_prism(p, s.data.areas[selected_.index], Qt::white, true);
    else if (selected_.kind == Pick::Kind::Object && !s.objects[selected_.index].picture.body.isNull()) p.drawRect(QRectF(s.objects[selected_.index].bounds()).adjusted(-2, -2, 2, 2));
    else if (const QPoint at = place_of(s, selected_); at != QPoint(-1, -1)) p.drawEllipse(QPointF(at), 12 * pixel(), 12 * pixel());
}

void LevelView::paint_over(QPainter& p) { // texts keep their size
    const Scene& s = *scene_;
    const QRectF window = QRectF(rect());
    std::vector<QRectF> taken; // texts never cover each other: they move down, or are left out
    const auto label = [&](QPointF map, const QString& text, QColor color, QPointF shift = {8, -8}, bool must = true) {
        QPointF at = to_view(map) + shift;
        const auto box_of = [&] { return QRectF(at.x() - 3, at.y() - p.fontMetrics().ascent() - 1, p.fontMetrics().horizontalAdvance(text) + 6, p.fontMetrics().height() + 2); };
        const auto covered = [&] { return std::ranges::any_of(taken, [&](const QRectF& r) { return r.intersects(box_of()); }); };
        if (!box_of().intersects(window)) return;
        if (must) at.setX(std::max(std::min(at.x(), width() - box_of().width()), 4.0));
        for (int tries = 0; must && tries < 8 && covered(); ++tries) at.ry() += p.fontMetrics().height() + 3;
        if (!must && covered()) return;
        const QRectF box = box_of();
        taken.push_back(box);
        p.fillRect(box, QColor(10, 12, 20, 190));
        p.setPen(color);
        p.drawText(at, text);
    };
    if (layer(Layer::Grid)) if (const LevelMap* m = s.data.level.map(0))
        for (int y = 0; y < m->height; ++y) for (int x = 0; x < m->width; ++x) if (const int cell = m->cell(x, y)) label(QPointF(x * m->tile_width, y * m->tile_height), QString::number(cell), Qt::white, {6, 16});
    if (layer(Layer::Doors)) {
        const auto place = [](const std::string& level) { const auto cut = level.rfind('\\'), before = level.rfind('\\', cut - 1); return text(std::string_view(level).substr(before + 1, cut - before - 1)).toUpper(); };
        for (const SceneExit& e : s.exits) for (const size_t a : e.areas) label(bounds(s.data.areas[a]).center(), "exit to " + place(e.level), QColor("#ff9d2e"));
        for (size_t i = 0; i < s.entrances.size(); ++i) {
            const SceneEntrance& e = s.entrances[i];
            const QPointF at = to_view(on_map(e.x, e.y, e.z));
            p.setPen(QPen(Qt::black, 1));
            p.setBrush(QColor("#c59bff"));
            p.drawPolygon(QPolygonF{at, at + QPointF(-6, -11), at + QPointF(6, -11)});
            label(on_map(e.x, e.y, e.z), QString("from exit %1").arg(e.code), QColor("#c59bff"), {9, 4});
        }
        if (const SceneObject* hero = hero_of(s)) {
            const QPointF at = to_view(hero->foot());
            p.setPen(QPen(Qt::black, 1));
            p.setBrush(QColor("#5cf08a"));
            p.drawPolygon(QPolygonF{at, at + QPointF(-7, -13), at + QPointF(7, -13)});
            label(hero->foot(), "start", QColor("#5cf08a"), {10, 4});
        }
    }
    if (layer(Layer::Names)) for (const SceneObject& o : s.objects) label(o.foot(), QString("%1 %2").arg(o.name).arg(o.index), QColor("#f2f4fa"), {6, 14}, false);
    if (lighting_.split) {
        p.setPen(QPen(Qt::white, 1));
        p.drawLine(width() / 2, 0, width() / 2, height());
        const auto corner = [&](double x, const QString& t) { p.fillRect(QRectF(x, 6, p.fontMetrics().horizontalAdvance(t) + 12, p.fontMetrics().height() + 6), QColor(10, 12, 20, 200)); p.setPen(Qt::white); p.drawText(QPointF(x + 6, 9 + p.fontMetrics().ascent()), t); };
        corner(width() / 2.0 - p.fontMetrics().horizontalAdvance("Original") - 18, "Original");
        corner(width() / 2.0 + 6, "Enhanced");
    }
}
} // namespace ijh::inspector
