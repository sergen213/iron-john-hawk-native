#pragma once
#include "inspector/widgets.h"

namespace ijh::inspector {
enum class Layer : uint8_t { Tiles, Grid, Objects, Shadows, Covering, Names, Masks, Walkable, Solid, Trigger, LightAreas, Paths, Lights, Doors, Edges, Bodies, Feet };
constexpr int layer_count = 17;
struct LayerInfo { const char *name, *tip; };
extern const LayerInfo layer_infos[layer_count];
enum class Ground : uint8_t { Map, Height, Depth, ObjectLight, Nothing }; // what is drawn below everything

struct Pick {
    enum class Kind : uint8_t { None, Object, Area, Light, Path, Exit, Entrance, Start };
    Kind kind = Kind::None;
    size_t index = 0; // into the list of the scene
    bool operator==(const Pick&) const = default;
};
Facts facts_of(const Scene&, const Library&, const Pick&);
QPoint place_of(const Scene&, const Pick&); // on the map
QRgb area_color(formats::Area::Kind);

struct Lighting {
    bool shade_objects = false;     // with ambient light, light areas and lights, like the game
    bool enhanced = false;          // light on the ground and soft shadows
    bool split = false;             // original at the left, enhanced at the right of the middle
    double gain = 0.55, softness = 50, opacity = 100;
    std::vector<Light> extra;       // test lights
};

class LevelView : public PanView {
    Q_OBJECT
public:
    explicit LevelView(QWidget* parent = nullptr);
    void set_scene(std::shared_ptr<const Scene>, bool keep_view = false);
    const std::shared_ptr<const Scene>& scene() const { return scene_; }
    void set_layer(Layer, bool on);
    bool layer(Layer l) const { return layers_ >> int(l) & 1; }
    void set_lighting(Lighting);
    const Lighting& lighting() const { return lighting_; }
    void set_ground(Ground, QImage picture = {});
    void set_masks(Pyramid masks) { masks_ = std::move(masks); update(); } // for Layer::Masks, made on demand
    bool has_masks() const { return !masks_.empty(); }
    void select(Pick, bool center);
    const Pick& selected() const { return selected_; }
    std::vector<Pick> picks_at(QPointF map) const; // what the visible layers show there, front to back
    // Places on the floor that the program draws at this point of the map, the open ground last.
    struct Place { int x, y, z, area; };
    std::vector<Place> places_at(QPointF map) const;
signals:
    void picked(const Pick&, QPointF map);
protected:
    void paint_content(QPainter&, const QRectF& visible) override;
    void paint_over(QPainter&) override;
    double fit_limit() const override { return 2; }
private:
    void paint_scene(QPainter&, const QRectF& visible, bool enhanced);
    void paint_prism(QPainter&, const formats::Area&, const QColor&, bool strong);
    void prepare(); // pictures that depend on the light
    void take_click(QPointF);
    double pixel() const { return 1 / zoom(); } // a point of the window in map pixels
    struct Shaded { QImage body, body_cut, soft; int pad = 0; };
    std::shared_ptr<const Scene> scene_;
    uint32_t layers_ = 0;
    Lighting lighting_;
    Ground ground_ = Ground::Map;
    QImage ground_picture_;
    Pyramid masks_;
    std::vector<Shaded> shaded_; // per object
    std::vector<Glow> glows_;
    Pick selected_;
    QPointF last_click_{-1e9, -1e9};
    size_t click_turn_ = 0;
};
} // namespace ijh::inspector
