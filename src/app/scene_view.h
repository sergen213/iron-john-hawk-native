#pragma once
// Composes the enhanced picture from captured scenes (scene/scene.h) in the resolution of the window. The program makes
// 14.4 pictures a second; positions between two of them are interpolated, so what is shown runs one of its steps behind.
#include <deque>
#include <unordered_map>
#include "core/config.h"
#include "renderer/canvas.h"
#include "scene/scene.h"

namespace ijh::app {
struct SceneFrame { LayerId layer = 0; int view_w = 0, view_h = 0; int offset_x = 0; bool moving = false; }; // offset_x: view inside the game's picture

class SceneView {
public:
    explicit SceneView(const Settings& s) : settings_(s) {}
    void add(scene::ScenePtr);                         // null: the program shows something else
    bool active() const { return !history_.empty(); }
    // Draws the picture for the moment `now` (CLOCK_MONOTONIC nanoseconds). `scale`: window pixels per game pixel.
    SceneFrame draw(Canvas&, int64_t now, double scale);
    void release(Canvas&);
private:
    struct Texture { TextureId id = 0; float factor = 1; int pad = 0; /* game pixels around the picture */ uint64_t used = 0; size_t bytes = 0; };
    const Texture& texture(Canvas&, const scene::Image&);
    void upload_shadow(Canvas&, const scene::Image&, Texture&);
    void evict(Canvas&);

    const Settings& settings_;
    std::deque<scene::ScenePtr> history_;              // oldest first
    std::unordered_map<uint64_t, Texture> textures_;
    LayerId layer_ = 0;
    int layer_w_ = 0, layer_h_ = 0, layer_scale_ = 0;
    TextureId overlay_ = 0, blob_ = 0;
    int overlay_w_ = 0, overlay_h_ = 0;
    const scene::Scene* overlay_of_ = nullptr;
    uint64_t frame_ = 0;
    size_t texture_bytes_ = 0;
    std::vector<SpriteDraw> draws_;
};
} // namespace ijh::app
