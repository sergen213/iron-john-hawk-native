#pragma once
// Composes the enhanced picture from captured scenes (scene/scene.h) in the resolution of the window. The program makes
// 14.4 pictures a second; positions between two of them are interpolated, so what is shown runs one of its steps behind.
#include <deque>
#include <map>
#include <unordered_map>
#include <memory>
#include "core/config.h"
#include "core/paths.h"
#include "enhance/service.h"
#include "renderer/canvas.h"
#include "scene/scene.h"

namespace ijh::app {
struct SceneFrame { LayerId layer = 0; int view_w = 0, view_h = 0; bool moving = false; };

class SceneView {
public:
    SceneView(const Settings&, const Paths&);
    void add(scene::ScenePtr);                         // null: the program shows something else
    bool active() const { return !history_.empty(); }
    // Draws the picture for the moment `now` (CLOCK_MONOTONIC nanoseconds). `scale`: window pixels per game pixel.
    SceneFrame draw(Canvas&, int64_t now, double scale);
    // The program's own picture, enlarged like the rest: menus, films, dialogs. The texture is 0 until the first one is ready;
    // after that it is the newest that is, which may be a frame or two old. `pixels` null: nothing new.
    struct Enlarged { TextureId texture = 0; int w = 0, h = 0; }; // size in texels
    Enlarged picture(Canvas&, const uint16_t* pixels, int stride, int w, int h);
    // An image that is always there, such as the pointer. Enlarged when that is ready.
    struct Single { TextureId texture = 0; float factor = 1; };
    Single single(Canvas& c, const scene::Image& i) { take_results(c); const Texture& t = texture(c, i, false); return {t.id, t.factor}; }
    void forget_picture() { picture_.key = picture_.wanted = 0; }
    bool picture_waits() const { return picture_.wanted != picture_.key; }
    void release(Canvas&);
private:
    struct Live { TextureId id = 0; int w = 0, h = 0; uint64_t key = 0, wanted = 0; }; // changes all the time, replaced when ready
    struct Shine { std::array<uint8_t, 3> rgb{}; float strength = 0; };                // light that a picture gives off
    struct Texture { TextureId id = 0; float factor = 1; int pad = 0; /* game pixels around the picture */ uint64_t used = 0; size_t bytes = 0; };
    const Texture& texture(Canvas&, const scene::Image&, bool tile);
    void upload_shadow(Canvas&, const scene::Image&, Texture&);
    void evict(Canvas&);
    void take_results(Canvas&);
    void put(Canvas&, Live&, const enhance::Picture&);
    void enlarge(const scene::Image&, bool tile, int level);
    void request(uint64_t key, enhance::Kind, int priority, bool keep, std::function<enhance::Source()>);
    const Shine& shine(const scene::Image&, bool additive);

    const Settings& settings_;
    std::deque<scene::ScenePtr> history_;              // oldest first
    std::map<std::pair<int, int>, scene::Sprite> tiles_; // of this level, as last seen; an eased camera still shows what the program has left
    uint32_t level_ = 0;
    struct { double x = 0, y = 0; int64_t time = 0; bool set = false; } eased_;
    std::unordered_map<uint64_t, Texture> textures_;
    LayerId layer_ = 0;
    int layer_w_ = 0, layer_h_ = 0, layer_scale_ = 0;
    TextureId overlay_ = 0, blob_ = 0;
    Live display_, picture_;                           // the program's display in a level, and its whole picture elsewhere
    std::unordered_map<uint64_t, Shine> shines_;
    std::unique_ptr<enhance::LevelArts> arts_;         // outlives the service, whose threads use it
    std::unique_ptr<enhance::Service> service_;
    int overlay_w_ = 0, overlay_h_ = 0;
    scene::ScenePtr overlay_of_, overlay_of_shown_;    // kept: the address of a freed scene may be that of the next one
    uint64_t frame_ = 0;
    size_t texture_bytes_ = 0;
    std::vector<SpriteDraw> draws_;
};
} // namespace ijh::app
