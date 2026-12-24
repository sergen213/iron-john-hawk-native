#include "app/scene_view.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>

namespace ijh::app {
using namespace scene;
namespace {
constexpr int64_t kReady = 10'000'000;           // ns after the start of a game step in which its picture is finished
constexpr int64_t kLongestStep = 250'000'000;    // slower than that is a pause, not motion
constexpr double kJump = 160;                    // game pixels per step; farther is a teleport
constexpr size_t kTextureBudget = 1024u << 20;

struct Point { double x = 0, y = 0; };
double mix(double a, double b, double t) { return a + (b - a) * t; }
uint32_t tint(const std::array<uint8_t, 3>& l, double alpha, double gain = 1) {
    const auto c = [&](uint8_t v) { return uint32_t(std::clamp((v + 1) / 256.0 * 255 * gain, 0.0, 255.0) + 0.5); };
    return c(l[0]) | c(l[1]) << 8 | c(l[2]) << 16 | uint32_t(alpha * 255 + 0.5) << 24;
}
} // namespace

void SceneView::add(ScenePtr s) {
    if (!s) { history_.clear(); return; }
    if (!history_.empty() && (history_.back()->level != s->level || history_.back()->width != s->width)) history_.clear();
    history_.push_back(std::move(s));
    while (history_.size() > 4) history_.pop_front();
}

const SceneView::Texture& SceneView::texture(Canvas& c, const Image& i) {
    Texture& t = textures_[i.key];
    t.used = frame_;
    if (!t.id) {
        t.id = c.create_texture(i.w, i.h, PixelFormat::RGBA8, false);
        c.update_texture(t.id, {0, 0, i.w, i.h}, i.rgba.data(), size_t(i.w) * 4);
        t.factor = 1; t.bytes = i.rgba.size() * 4;
        texture_bytes_ += t.bytes;
    }
    return t;
}
void SceneView::evict(Canvas& c) {
    if (texture_bytes_ < kTextureBudget) return;
    std::vector<std::pair<uint64_t, uint64_t>> age;  // last use, key
    for (const auto& [key, t] : textures_) if (t.used + 2 < frame_) age.emplace_back(t.used, key);
    std::ranges::sort(age);
    for (const auto& [used, key] : age) {
        if (texture_bytes_ < kTextureBudget * 3 / 4) break;
        const auto it = textures_.find(key);
        c.destroy_texture(it->second.id);
        texture_bytes_ -= it->second.bytes;
        textures_.erase(it);
    }
}
void SceneView::release(Canvas& c) {
    for (const auto& [key, t] : textures_) c.destroy_texture(t.id);
    textures_.clear(); texture_bytes_ = 0;
    if (layer_) c.destroy_layer(layer_);
    if (overlay_) c.destroy_texture(overlay_);
    layer_ = 0; overlay_ = 0; overlay_of_ = nullptr;
}

SceneFrame SceneView::draw(Canvas& c, int64_t now, double scale) {
    SceneFrame out;
    if (history_.empty()) return out;
    ++frame_;
    // The newest picture whose time has come, and the one before it.
    const bool interpolate = settings_.smooth_motion || settings_.camera != Camera::Original;
    size_t n = history_.size() - 1;
    if (interpolate) while (n > 0 && history_[n]->time + kReady > now) --n;
    const Scene& b = *history_[n];
    const Scene& a = n > 0 ? *history_[n - 1] : b;
    double t = 1;
    if (const int64_t step = b.time - a.time; interpolate && &a != &b && step > 0 && step < kLongestStep) t = std::clamp(double(now - b.time - kReady) / double(step), 0.0, 1.0);
    out.moving = interpolate && (t < 1 || n + 1 < history_.size());

    // A map narrower than the view is shown whole, in the middle of the window.
    out.view_w = std::min(b.width, b.map_w); out.view_h = std::min(b.height, b.map_h);
    out.offset_x = 0;
    const int k = std::clamp(int(std::ceil(scale - 0.01)), 1, 8);
    if (layer_ && (layer_w_ != out.view_w || layer_h_ != out.view_h || layer_scale_ != k)) { c.destroy_layer(layer_); layer_ = 0; }
    if (!layer_) { layer_ = c.create_layer(out.view_w, out.view_h, k); layer_w_ = out.view_w; layer_h_ = out.view_h; layer_scale_ = k; }
    out.layer = layer_;

    const double grid = settings_.camera == Camera::PixelPerfect ? 1 : k; // positions per game pixel
    const auto snap = [&](double v) { return std::round(v * grid) / grid; };
    Point camera{double(b.camera_x), double(b.camera_y)};
    if (settings_.camera != Camera::Original && std::abs(b.camera_x - a.camera_x) < kJump && std::abs(b.camera_y - a.camera_y) < kJump)
        camera = {snap(mix(a.camera_x, b.camera_x, t)), snap(mix(a.camera_y, b.camera_y, t))};
    const Point view{b.camera_x - camera.x, b.camera_y - camera.y};       // from b's screen coordinates to the ones shown

    draws_.clear();
    const auto add = [&](const Sprite& s, double x, double y, Rect clip) {
        const Texture& tex = texture(c, *s.image);
        const float w = float(s.image->w * tex.factor), h = float(s.image->h * tex.factor);
        SpriteDraw d;
        d.texture = tex.id;
        d.source = s.mirrored ? RectF{w, 0, -w, h} : RectF{0, 0, w, h};
        d.dest = {float(x), float(y), float(s.image->w), float(s.image->h)};
        d.clip = clip;
        d.linear = tex.factor > 1;
        switch (s.mix) {
        case Mix::Opaque: d.color = tint(s.light, 1); break;
        case Mix::Half: d.color = tint(s.light, 0.5); break;
        case Mix::Add: d.color = tint(s.light, 1); d.blend = Blend::Additive; break;
        case Mix::Shadow: d.color = uint32_t(0.5 * settings_.shadow_opacity / 100.0 * 255 + 0.5) << 24; d.blend = Blend::Multiply; break;
        }
        draws_.push_back(d);
        if (s.scan_row >= 0 && s.scan_row < s.image->h) { // the row that runs over a teleporting figure
            d.source = {d.source.x, float(s.scan_row * tex.factor), d.source.w, float(tex.factor)};
            d.dest.y += float(s.scan_row); d.dest.h = 1;
            d.color = 0xffff8000;
            draws_.push_back(d);
        }
    };

    // Moving the camera back towards a needs the tiles that only a saw.
    std::map<std::pair<int, int>, const Sprite*> tiles;
    for (const Scene* s : {&a, &b}) for (const auto& q : s->tiles) tiles[{q.tile_x, q.tile_y}] = &q;
    for (const auto& [at, q] : tiles) {
        Sprite plain = *q;
        plain.mix = Mix::Opaque; plain.light = {255, 255, 255};
        add(plain, at.first * b.tile_w - camera.x, at.second * b.tile_h - camera.y, {});
    }

    // Objects: where they stand is interpolated, not the corners of their pictures, which differ from phase to phase.
    std::map<std::pair<int, uint32_t>, Point> before;
    if (settings_.smooth_motion && t < 1)
        for (const auto& s : a.sprites) if (s.object >= 0) before[{s.object, s.serial}] = {double(s.foot_x + a.camera_x), double(s.foot_y + a.camera_y)};
    std::vector<Point> shift(b.sprites.size(), view);
    for (size_t i = 0; i < b.sprites.size(); ++i) {
        const Sprite& s = b.sprites[i];
        Rect clip;
        if (s.image->scenery) {
            if (s.owner >= 0) { // covers the sprite before it wherever that one is now
                const Sprite& o = b.sprites[size_t(s.owner)];
                const double x = o.x + shift[size_t(s.owner)].x, y = o.y + shift[size_t(s.owner)].y;
                const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
                clip = {x0, y0, int(std::ceil(x + o.image->w)) - x0, int(std::ceil(y + o.image->h)) - y0};
            }
        } else if (s.object >= 0) {
            if (const auto it = before.find({s.object, s.serial}); it != before.end()) {
                const Point to{double(s.foot_x + b.camera_x), double(s.foot_y + b.camera_y)};
                if (std::abs(to.x - it->second.x) < kJump && std::abs(to.y - it->second.y) < kJump)
                    shift[i] = {snap(view.x + (it->second.x - to.x) * (1 - t)), snap(view.y + (it->second.y - to.y) * (1 - t))};
            }
        }
        add(s, s.x + shift[i].x, s.y + shift[i].y, clip);
    }

    const Overlay& o = b.overlay;
    if (o.w > 0 && o.h > 0) {
        if (overlay_ && (overlay_w_ != o.w || overlay_h_ != o.h)) { c.destroy_texture(overlay_); overlay_ = 0; }
        if (!overlay_) { overlay_ = c.create_texture(o.w, o.h, PixelFormat::RGBA8, false); overlay_w_ = o.w; overlay_h_ = o.h; overlay_of_ = nullptr; }
        if (overlay_of_ != &b) { c.update_texture(overlay_, {0, 0, o.w, o.h}, o.rgba.data(), size_t(o.w) * 4); overlay_of_ = &b; }
        SpriteDraw d;
        d.texture = overlay_;
        d.source = {0, 0, float(o.w), float(o.h)};
        d.dest = {float(o.x), float(o.y), float(o.w), float(o.h)};
        d.linear = false;
        draws_.push_back(d);
    }
    c.draw(layer_, draws_);
    evict(c);
    return out;
}
} // namespace ijh::app
