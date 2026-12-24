#pragma once
// A level prepared for drawing: pictures of the objects, what covers them, how they are lit, where its exits are.
// Uses the rules of the program (addresses in scene.cpp), not only the data of the files.
#include "inspector/library.h"
#include "formats/save.h"
#include <QImage>
#include <QPainter>
#include <array>

namespace ijh::inspector {
QImage to_qimage(const formats::Image&);
inline QString text(std::string_view s) { return QString::fromLatin1(s.data(), qsizetype(s.size())); } // the game's texts have one byte per character

// A large picture with smaller copies, so that showing all of it is as fast as showing a part.
class Pyramid {
public:
    Pyramid() = default;
    explicit Pyramid(QImage);
    bool empty() const { return levels_.empty(); }
    QSize size() const { return empty() ? QSize() : levels_[0].size(); }
    const QImage& image(size_t level = 0) const { return levels_[std::min(level, levels_.size() - 1)]; }
    // `painter` has the coordinates of the full picture; `part` is what can be seen of it.
    void draw(QPainter&, const QRectF& part, double zoom) const;
private:
    std::vector<QImage> levels_;
};

struct Frame { QImage body, shadow; QPoint body_at, shadow_at; }; // places of the left top corners relative to the object
std::optional<Frame> make_frame(const formats::Sprite&, int direction, int index, std::string& error);
const formats::FramePart* body_of(const formats::SpriteFrame&); // the collision cylinder

using Rgb = std::array<uint8_t, 3>;
struct Light { int x = 0, y = 0, z = 0; Rgb rgb{}; int range = 0; };

struct SceneObject {
    int index = 0;        // in the level or saved game
    int handle = 0, action = 0, direction = 0;
    QString name;         // of its script
    std::string sprite;
    int frame = 0;
    int x = 0, y = 0, z = 0;
    int floor = 0;        // height of the floor under it, where the shadow lies
    int radius = 0, height = 0; // collision cylinder
    bool body_from_script = false; // set when the object is created, not by the animation
    Rgb own{};            // light of its own
    Frame picture;        // places are on the map
    QImage body_cut, shadow_cut; // without the parts that areas cover; null: nothing is covered
    QRect bounds() const { return QRect(picture.body_at, picture.body.size()); }
    QPoint foot() const { return {x, y - z}; }
};
struct SceneExit { std::string level, script; int procedure = 0, line = 0, area_id = 0; std::vector<size_t> areas; }; // area_id 0: not found in the script
struct SceneEntrance { int code = 0; int x = 0, y = 0, z = 0; std::string script; int line = 0; };

struct Scene {
    formats::LevelData data;
    Pyramid map;
    std::vector<SceneObject> objects; // back to front
    std::vector<SceneExit> exits;
    std::vector<SceneEntrance> entrances; // where the hero appears when he comes from another level
    std::vector<formats::MapEdge> edges;
    std::vector<std::string> problems;
    Rgb ambient{255, 255, 255};
};
std::shared_ptr<const Scene> load_scene(const Library&, std::string_view level, std::string& error);
// The same level as a saved game has it: objects, areas and lights come from the state.
std::shared_ptr<const Scene> load_scene(const Library&, std::string_view level, const formats::LevelState&, std::string& error);

// Rules of the program.
bool contains(const formats::Area&, int x, int y);                 // the floor point lies in the polygon
bool hides(const formats::Area&, int x, int y, int z);             // an object standing there is drawn behind the area
int floor_at(const std::vector<formats::Area>&, int x, int y, int z); // the highest upper side that is not above z
Rgb light_at(const std::vector<formats::Area>&, const std::vector<Light>&, Rgb ambient, Rgb own, int x, int y, int z, int height);
std::vector<Light> lights_of(const formats::Level&);

// What a pixel of the map shows, reconstructed from the masks: the place on the floor and its height. One sample per `step` pixels.
struct Surface {
    static constexpr int step = 4;
    struct Point { int16_t y = 0, z = 0, area = -1; }; // -1: open ground, taken as height 0
    int width = 0, height = 0;
    std::vector<Point> points;
    const Point& at(int map_x, int map_y) const { return points[size_t(std::clamp(map_y / step, 0, height - 1)) * size_t(width) + size_t(std::clamp(map_x / step, 0, width - 1))]; }
};
Surface make_surface(const Scene&, const std::atomic<bool>& stop);
QImage height_picture(const Surface&);                                    // colours of height_color
QImage depth_picture(const Surface&);                                     // far is dark, near is light
QImage light_picture(const Surface&, const Scene&, const std::vector<Light>& extra); // how bright an object there would be
QColor height_color(double share);                                        // 0 to 1
QImage mask_picture(const Scene&, const std::atomic<bool>& stop);         // every area in its own colour
// Light on the ground like the enhanced picture of the game draws it (src/app/scene_view.cpp): the map once more, added.
struct Glow { QImage image; QRect place; };
Glow make_glow(const Scene&, const Light&, double gain);
QImage soften(const QImage& shadow, double radius, int& pad); // the soft shadows of the enhanced picture
QImage tinted(const QImage&, Rgb);
} // namespace ijh::inspector
