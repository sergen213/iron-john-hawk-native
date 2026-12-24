#include "inspector/describe.h"
#include "inspector/level_view.h"
#include "inspector/pages.h"
#include "launcher/theme.h"
#include <QHeaderView>
#include <QSlider>
#include <QTabWidget>
#include <QVBoxLayout>

namespace ijh::inspector {
using namespace formats;
namespace {
constexpr int kind_role = Qt::UserRole, index_role = Qt::UserRole + 1, target_role = Qt::UserRole + 2;

QString level_name(std::string_view path) { // folder of the level
    const size_t cut = path.rfind('\\');
    return file_name(path.substr(0, cut == std::string_view::npos ? 0 : cut));
}

// Bars of the heights of the ground.
class Legend : public QWidget {
public:
    Legend() { setFixedHeight(34); setMinimumWidth(150); }
    void set_highest(int z) { highest_ = z; update(); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        for (int x = 0; x < width(); ++x) p.fillRect(x, 2, 1, 12, height_color(double(x) / std::max(width() - 1, 1)));
        p.setPen(launcher::theme().muted);
        p.drawText(QRect(0, 14, width(), 20), Qt::AlignLeft | Qt::AlignVCenter, "height 0");
        p.drawText(QRect(0, 14, width(), 20), Qt::AlignRight | Qt::AlignVCenter, QString::number(highest_));
    }
private:
    int highest_ = 0;
};

class LevelPage : public PageBase {
public:
    LevelPage(Session& session, LevelMode mode) : PageBase(session), mode_(mode), list_(new EntryList("levels")), view_(new LevelView), tabs_(new QTabWidget), picked_(new FactView), level_facts_(new FactView),
        objects_(tree("Objects", {"Object", "Place"})), areas_(tree("Areas", {"Area", "Heights"})), doors_(tree("Exits", {"Exit", "From"})), script_(tool_button("Script", "script", "The script of this object")), animation_(tool_button("Animation", "animation", "The animation of this object")) {
        auto* bar = new QWidget;
        std::vector<QWidget*> widgets{view_->zoom_controls()};
        if (mode == LevelMode::Lighting) add_lighting_controls(widgets);
        for (const Layer layer : layers()) {
            const auto& info = layer_infos[size_t(layer)];
            auto* b = tool_button(info.name, nullptr, info.tip, true);
            b->setProperty("layer", int(layer));
            b->setChecked(starts_on(layer));
            view_->set_layer(layer, starts_on(layer));
            connect(b, &QToolButton::toggled, this, [this, layer](bool on) { view_->set_layer(layer, on); if (on && layer == Layer::Masks) make_masks(); });
            widgets.push_back(b);
        }
        auto* wrap = flow({}, 0);
        for (auto* w : widgets) wrap->addWidget(w);
        bar->setLayout(wrap);

        auto* links = new QWidget;
        links->setLayout(flow({script_, animation_}, 0));
        std::vector<QWidget*> selection{picked_, links};
        if (mode == LevelMode::Collision) { legend_ = new Legend; selection = {small_label("Upper sides of solid areas"), legend_, picked_, links}; }
        auto* box = new QWidget;
        auto* column_layout = new QVBoxLayout(box);
        column_layout->setContentsMargins(0, 6, 0, 0);
        for (auto* w : selection) column_layout->addWidget(w, w == picked_ ? 1 : 0);
        tabs_->addTab(box, "Chosen");
        tabs_->addTab(level_facts_, "Level");
        tabs_->addTab(objects_, "Objects");
        tabs_->addTab(areas_, "Areas");
        tabs_->addTab(doors_, "Exits");
        tabs_->setUsesScrollButtons(true);
        arrange(list_, column({bar, view_}, 1), tabs_, 190, 330);
        show_pick({}, {});

        connect(list_, &EntryList::chosen, this, [this](const QString& key) { open(key.toStdString()); });
        connect(view_, &LevelView::picked, this, [this](const Pick& pick, QPointF map) {
            if (test_ && test_->isChecked()) return place_light(map);
            show_pick(pick, map);
            tabs_->setCurrentIndex(0);
        });
        connect(view_, &PanView::hovered, this, [this](QPointF p) { emit status(where(p)); });
        for (auto* t : {objects_, areas_, doors_}) connect(t, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) { if (item) pick_from(item); });
        connect(objects_, &QTreeWidget::itemActivated, this, [this] { tabs_->setCurrentIndex(0); });
        connect(areas_, &QTreeWidget::itemActivated, this, [this] { tabs_->setCurrentIndex(0); });
        connect(doors_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) { if (const auto target = item->data(0, target_role).toString(); !target.isEmpty()) list_->select(target.toStdString()); });
        connect(script_, &QToolButton::clicked, this, [this] { if (!script_path_.isEmpty()) emit session_.show_requested(script_path_, script_line_); });
        connect(animation_, &QToolButton::clicked, this, [this] { if (!animation_path_.isEmpty()) emit session_.show_requested(animation_path_, 0); });
        connect(&session_, &Session::opened, this, [this] { fill(); });
        fill();
    }
    void show_resource(const QString& path, int) override {
        std::string key = normalise_name(path.toStdString());
        if (key.ends_with(".y")) key.replace(key.size() - 1, 1, "txt");
        if (key.empty() || !list_->select(key)) if (!list_->current()) list_->select_first();
    }

private:
    std::vector<Layer> layers() const {
        using enum Layer;
        switch (mode_) {
        case LevelMode::Map: return {Tiles, Grid, Objects, Shadows, Covering, Names, Masks, Solid, Trigger, LightAreas, Paths, Lights, Doors, Edges};
        case LevelMode::Collision: return {Tiles, Walkable, Solid, Trigger, Objects, Bodies, Feet, Names, Paths, Doors, Edges};
        case LevelMode::Lighting: return {Objects, Shadows, Covering, Masks, LightAreas, Lights};
        }
        return {};
    }
    bool starts_on(Layer layer) const {
        using enum Layer;
        switch (mode_) {
        case LevelMode::Map: return layer == Tiles || layer == Objects || layer == Shadows || layer == Covering || layer == Doors;
        case LevelMode::Collision: return layer == Tiles || layer == Walkable || layer == Trigger || layer == Bodies || layer == Feet;
        case LevelMode::Lighting: return layer == Objects || layer == Shadows || layer == Covering || layer == Lights || layer == LightAreas;
        }
        return false;
    }
    static QTreeWidget* tree(const char* name, const QStringList& columns) {
        auto* t = new QTreeWidget;
        t->setHeaderLabels(columns);
        t->setRootIsDecorated(false);
        t->setUniformRowHeights(true);
        t->setSortingEnabled(false);
        t->setAccessibleName(name);
        t->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        t->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        t->header()->setStretchLastSection(false);
        return t;
    }
    void add_lighting_controls(std::vector<QWidget*>& widgets) {
        view_->set_layer(Layer::Tiles, true);
        ground_ = choice("Ground", {"Map", "Height of the ground", "Depth", "Light on objects", "No ground"});
        ground_->setObjectName("ground");
        ground_->setToolTip("Map: the picture itself. Height and depth: reconstructed from the masks of the areas. Light on objects: how bright an object would be that stands there");
        look_ = choice("Lighting", {"Original", "Enhanced, low", "Enhanced, medium", "Enhanced, high", "Original | enhanced"});
        look_->setObjectName("look");
        look_->setCurrentIndex(4);
        look_->setToolTip("Enhanced: lights of shots and fires also fall on the ground, and shadows are soft, as in the enhanced picture of the game");
        shade_ = tool_button("Shading", nullptr, "Objects take the light of their place, like in the game", true);
        shade_->setChecked(true);
        test_ = tool_button("Test light", "light", "Click on the map to place the light of a shot, a fire or an explosion", true);
        test_->setProperty("test_light", true);
        color_ = choice("Kind of the test light", {"Shot", "Fire", "Explosion", "White"});
        softness_ = new QSlider(Qt::Horizontal);
        softness_->setRange(0, 100);
        softness_->setValue(50);
        softness_->setFixedWidth(90);
        softness_->setAccessibleName("Softness of the shadows");
        softness_->setToolTip("Softness of the shadows");
        for (auto* w : std::initializer_list<QWidget*>{ground_, look_, test_, color_, shade_, small_label("Softness"), softness_}) widgets.push_back(w);
        connect(ground_, &QComboBox::currentIndexChanged, this, [this] { make_ground(); });
        connect(look_, &QComboBox::currentIndexChanged, this, [this] { apply_lighting(); });
        connect(shade_, &QToolButton::toggled, this, [this] { apply_lighting(); });
        connect(softness_, &QSlider::valueChanged, this, [this] { apply_lighting(); });
        connect(color_, &QComboBox::currentIndexChanged, this, [this] { if (extra_) place_light({double(extra_->x), double(extra_->y - extra_->z)}); });
        connect(test_, &QToolButton::toggled, this, [this](bool on) {
            if (on) { place_light(view_->visible().center()); return; }
            extra_.reset();
            apply_lighting();
            make_ground();
        });
    }

    void fill() {
        std::vector<Entry> entries;
        if (session_.library())
            for (const LevelEntry& l : session_.library()->levels) entries.push_back({QString("%1  %2").arg(l.id).arg(level_name(l.path)), {}, l.path, l.id});
        list_->set_entries(std::move(entries));
        if (session_.library()) return;
        scene_.reset();
        view_->set_scene(nullptr);
        view_->set_message("No game is open");
        for (auto* t : {objects_, areas_, doors_}) t->clear();
        level_facts_->show_facts({});
        show_pick({}, {});
    }
    void open(const std::string& path) {
        path_ = path;
        view_->set_message("Loading " + level_name(path) + "…");
        surface_.reset();
        session_.load_level_scene(this, ticket_, path, [this](std::shared_ptr<const Scene> scene, const QString& error) {
            scene_ = std::move(scene);
            extra_.reset();
            if (test_) { const QSignalBlocker quiet(test_); test_->setChecked(false); }
            view_->set_scene(scene_);
            if (!scene_) view_->set_message(error);
            show_lists();
            show_pick({}, {});
            if (view_->layer(Layer::Masks)) make_masks();
            if (mode_ == LevelMode::Lighting) { apply_lighting(); make_ground(); }
        });
    }
    void show_lists() {
        for (auto* t : {objects_, areas_, doors_}) t->clear();
        Facts f;
        if (scene_) {
            add_level_facts(f, scene_->data);
            if (!scene_->problems.empty()) f.group("Problems");
            for (const auto& p : scene_->problems) f.note(text(p));
            const auto add = [](QTreeWidget* t, const QStringList& columns, Pick::Kind kind, size_t index) {
                auto* item = new QTreeWidgetItem(t, columns);
                item->setData(0, kind_role, int(kind));
                item->setData(0, index_role, int(index));
                item->setForeground(1, launcher::theme().muted);
                return item;
            };
            std::vector<size_t> order(scene_->objects.size());
            for (size_t i = 0; i < order.size(); ++i) order[i] = i;
            std::ranges::sort(order, {}, [&](size_t i) { return scene_->objects[i].index; });
            for (const size_t i : order) { const auto& o = scene_->objects[i]; add(objects_, {QString("%1  %2").arg(o.index).arg(o.name), QString("%1, %2, %3").arg(o.x).arg(o.y).arg(o.z)}, Pick::Kind::Object, i); }
            for (size_t i = 0; i < scene_->data.areas.size(); ++i) {
                const Area& a = scene_->data.areas[i];
                add(areas_, {QString("%1  %2%3%4").arg(i).arg(area_kinds[size_t(a.kind)], a.id ? QString("  id %1").arg(a.id) : QString(), a.mask.kind ? "  mask" : ""), QString("%1 to %2").arg(a.bottom).arg(a.top)}, Pick::Kind::Area, i)
                    ->setForeground(0, launcher::theme().dark ? QColor(area_color(a.kind)) : QColor(area_color(a.kind)).darker(220));
            }
            for (size_t i = 0; i < scene_->exits.size(); ++i) {
                const SceneExit& e = scene_->exits[i];
                auto* item = add(doors_, {"to " + level_name(e.level), e.areas.empty() ? QString("line %1").arg(e.line) : QString("area id %1").arg(e.area_id)}, Pick::Kind::Exit, i);
                item->setData(0, target_role, QString::fromStdString(e.level));
                item->setToolTip(0, "Enter opens that level");
            }
            for (size_t i = 0; i < scene_->entrances.size(); ++i) add(doors_, {QString("arrives from exit %1").arg(scene_->entrances[i].code), QString("%1, %2, %3").arg(scene_->entrances[i].x).arg(scene_->entrances[i].y).arg(scene_->entrances[i].z)}, Pick::Kind::Entrance, i);
            int highest = 0;
            for (const Area& a : scene_->data.areas) if (a.kind == Area::Kind::solid) highest = std::max(highest, a.top);
            if (legend_) legend_->set_highest(highest);
        }
        level_facts_->show_facts(f);
    }
    void pick_from(QTreeWidgetItem* item) {
        const Pick pick{Pick::Kind(item->data(0, kind_role).toInt()), size_t(item->data(0, index_role).toInt())};
        view_->select(pick, true);
        show_pick(pick, {});
    }
    void show_pick(const Pick& pick, std::optional<QPointF> map) {
        script_path_.clear();
        animation_path_.clear();
        script_line_ = 0;
        Facts f;
        if (scene_ && session_.library()) {
            f = facts_of(*scene_, *session_.library(), pick);
            if (pick.kind == Pick::Kind::Object || pick.kind == Pick::Kind::Start) {
                const SceneObject& o = scene_->objects[pick.index];
                animation_path_ = QString::fromStdString(o.sprite);
                if (const auto* h = scene_->data.level.handle(o.handle)) script_path_ = QString::fromStdString(GameFiles::compiled_name(h->script));
            } else if (pick.kind == Pick::Kind::Exit) { script_path_ = QString::fromStdString(GameFiles::compiled_name(scene_->exits[pick.index].script)); script_line_ = scene_->exits[pick.index].line; }
            else if (pick.kind == Pick::Kind::Entrance) { script_path_ = QString::fromStdString(GameFiles::compiled_name(scene_->entrances[pick.index].script)); script_line_ = scene_->entrances[pick.index].line; }
            if (map) {
                f.group("Point of the map");
                f.add("Pixel", QString("%1, %2").arg(int(map->x())).arg(int(map->y())));
                if (const auto* m = scene_->data.level.map(0)) {
                    f.add("Tile", QString("column %1, row %2").arg(int(map->x()) / m->tile_width).arg(int(map->y()) / m->tile_height));
                    f.add("In the tile", QString("%1, %2").arg(int(map->x()) % m->tile_width).arg(int(map->y()) % m->tile_height));
                }
                f.group("Places on the floor drawn here");
                for (const auto& p : view_->places_at(*map)) f.add(p.area < 0 ? QString("Open ground") : QString("On area %1").arg(p.area), QString("%1, %2, height %3").arg(p.x).arg(p.y).arg(p.z));
                if (const auto all = view_->picks_at(*map); all.size() > 1) {
                    f.group("Also here (click again)");
                    for (const Pick& other : all) {
                        if (other == pick) continue;
                        const Facts one = facts_of(*scene_, *session_.library(), other);
                        if (one.size() > 1) f.add(one[0].name, one[1].name + ": " + one[1].value);
                    }
                }
            } else if (pick.kind == Pick::Kind::None) f.note("Click on the map, or choose from the lists");
        }
        picked_->show_facts(f);
        script_->setEnabled(!script_path_.isEmpty());
        animation_->setEnabled(!animation_path_.isEmpty());
    }
    QString where(QPointF map) const {
        if (!scene_) return {};
        QString s = QString("map %1, %2").arg(int(std::floor(map.x()))).arg(int(std::floor(map.y())));
        const auto places = view_->places_at(map);
        if (places[0].area >= 0) s += QString("     on area %1: %2, %3, height %4").arg(places[0].area).arg(places[0].x).arg(places[0].y).arg(places[0].z);
        return s;
    }
    void make_masks() {
        if (!scene_ || view_->has_masks()) return;
        session_.run(this, mask_ticket_, [scene = scene_](const auto&, const std::atomic<bool>& stop) { return Pyramid(mask_picture(*scene, stop)); }, [this, scene = scene_](Pyramid masks) {
            if (scene == view_->scene()) view_->set_masks(std::move(masks));
        });
    }
    void apply_lighting() {
        Lighting l;
        const int look = look_->currentIndex();
        l.shade_objects = shade_->isChecked();
        l.split = look == 4;
        l.enhanced = look > 0 && look < 4;
        l.gain = look == 1 ? 0.35 : look == 3 ? 0.8 : 0.55; // SceneView::draw
        l.softness = softness_->value();
        if (extra_) l.extra = {*extra_};
        view_->set_lighting(std::move(l));
    }
    void place_light(QPointF map) {
        static constexpr struct { Rgb rgb; int range; } kinds[] = {{{255, 200, 110}, 60}, {{255, 140, 50}, 90}, {{255, 170, 80}, 200}, {{255, 255, 255}, 120}};
        const auto& kind = kinds[size_t(color_->currentIndex())];
        constexpr int height = 50; // of a gun
        const auto places = view_->places_at(map);
        const auto& on = places[0];
        extra_ = Light{on.x, on.y, on.z + height, kind.rgb, kind.range};
        if (!scene_) extra_.reset();
        apply_lighting();
        if (ground_->currentIndex() == int(Ground::ObjectLight)) make_ground();
    }
    void make_ground() {
        const Ground ground = Ground(ground_->currentIndex());
        view_->set_layer(Layer::Tiles, ground == Ground::Map);
        if (!scene_ || ground == Ground::Map || ground == Ground::Nothing) { ground_ticket_.cancel(); view_->set_ground(ground); return; }
        std::vector<Light> extra;
        if (extra_) extra.push_back(*extra_);
        using Result = std::pair<std::shared_ptr<const Surface>, QImage>;
        session_.run(this, ground_ticket_, [scene = scene_, surface = surface_, ground, extra](const auto&, const std::atomic<bool>& stop) {
            Result r{surface ? surface : std::make_shared<const Surface>(make_surface(*scene, stop)), {}};
            r.second = ground == Ground::Height ? height_picture(*r.first) : ground == Ground::Depth ? depth_picture(*r.first) : light_picture(*r.first, *scene, extra);
            return r;
        }, [this, ground, scene = scene_](Result r) {
            if (scene != scene_) return;
            surface_ = std::move(r.first);
            view_->set_ground(ground, std::move(r.second));
        });
    }

    const LevelMode mode_;
    EntryList* list_;
    LevelView* view_;
    QTabWidget* tabs_;
    FactView *picked_, *level_facts_;
    QTreeWidget *objects_, *areas_, *doors_;
    QToolButton *script_, *animation_;
    Legend* legend_ = nullptr;
    QComboBox *ground_ = nullptr, *look_ = nullptr, *color_ = nullptr;
    QToolButton *shade_ = nullptr, *test_ = nullptr;
    QSlider* softness_ = nullptr;
    std::shared_ptr<const Scene> scene_;
    std::shared_ptr<const Surface> surface_;
    std::optional<Light> extra_;
    std::string path_;
    QString script_path_, animation_path_;
    int script_line_ = 0;
    Ticket ticket_, mask_ticket_, ground_ticket_;
};
} // namespace
PageBase* make_level_page(Session& session, LevelMode mode) { return new LevelPage(session, mode); }
} // namespace ijh::inspector
