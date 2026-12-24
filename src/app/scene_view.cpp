#include "app/scene_view.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <tuple>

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
    if (!t.id && i.shadow && settings_.shadows == Shadows::Soft) upload_shadow(c, i, t);
    if (!t.id) {
        t.id = c.create_texture(i.w, i.h, PixelFormat::RGBA8, false);
        c.update_texture(t.id, {0, 0, i.w, i.h}, i.rgba.data(), size_t(i.w) * 4);
        t.factor = 1; t.bytes = i.rgba.size() * 4;
        texture_bytes_ += t.bytes;
    }
    return t;
}
// The original's shadows are on or off per pixel. Coverage at twice the resolution, blurred, with room for the blur.
void SceneView::upload_shadow(Canvas& c, const Image& i, Texture& t) {
    constexpr int kFactor = 2;
    const double radius = 0.8 + settings_.shadow_softness / 100.0 * 4;            // game pixels
    t.pad = int(std::ceil(radius * 1.5)) + 1; t.factor = kFactor;
    const int w = (i.w + 2 * t.pad) * kFactor, h = (i.h + 2 * t.pad) * kFactor, r = std::max(1, int(std::lround(radius * kFactor / 2)));
    std::vector<float> a(size_t(w) * size_t(h)), b(a.size());
    for (int y = 0; y < i.h * kFactor; ++y) for (int x = 0; x < i.w * kFactor; ++x)
        a[size_t(y + t.pad * kFactor) * size_t(w) + size_t(x + t.pad * kFactor)] = float(i.rgba[size_t(y / kFactor) * size_t(i.w) + size_t(x / kFactor)] >> 24) / 255;
    const auto box = [r](const float* from, float* to, int n, int step) {           // running mean of 2 r + 1 values
        float sum = 0;
        const auto at = [&](int k) { return k >= 0 && k < n ? from[ptrdiff_t(k) * step] : 0.0f; };
        for (int k = -r; k <= r; ++k) sum += at(k);
        for (int k = 0; k < n; ++k) { to[ptrdiff_t(k) * step] = sum / float(2 * r + 1); sum += at(k + r + 1) - at(k - r); }
    };
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < h; ++y) box(&a[size_t(y) * size_t(w)], &b[size_t(y) * size_t(w)], w, 1);
        for (int x = 0; x < w; ++x) box(&b[size_t(x)], &a[size_t(x)], h, w);
    }
    std::vector<uint32_t> px(a.size());
    for (size_t k = 0; k < px.size(); ++k) px[k] = uint32_t(std::clamp(a[k], 0.0f, 1.0f) * 255 + 0.5f) << 24;
    t.id = c.create_texture(w, h, PixelFormat::RGBA8, false);
    c.update_texture(t.id, {0, 0, w, h}, px.data(), size_t(w) * 4);
    t.bytes = px.size() * 4;
    texture_bytes_ += t.bytes;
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
    if (blob_) c.destroy_texture(blob_);
    layer_ = 0; overlay_ = 0; blob_ = 0; overlay_of_ = nullptr;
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
        const float pad = float(tex.pad), w = (float(s.image->w) + 2 * pad) * tex.factor, h = (float(s.image->h) + 2 * pad) * tex.factor;
        SpriteDraw d;
        d.texture = tex.id;
        d.source = s.mirrored ? RectF{w, 0, -w, h} : RectF{0, 0, w, h};
        d.dest = {float(x) - pad, float(y) - pad, float(s.image->w) + 2 * pad, float(s.image->h) + 2 * pad};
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
            d.source = {d.source.x, float(s.scan_row) * tex.factor, d.source.w, tex.factor};
            d.dest.y += float(s.scan_row); d.dest.h = 1;
            d.color = 0xffff8000;
            draws_.push_back(d);
        }
    };

    // Lights of shots, explosions and fires. The program shades figures with them but cannot light the ground.
    struct Glow { float x, y, range; uint32_t color; };
    std::vector<Glow> glows;
    if (settings_.lighting != Level::Off) {
        const double gain = settings_.lighting == Level::Low ? 0.35 : settings_.lighting == Level::Medium ? 0.55 : 0.8;
        const auto glow = [&](const Light& l, const Scene& s, double strength) {
            if (l.range > 0 && strength > 0) glows.push_back({float(l.x + s.camera_x - camera.x), float(l.y - l.z + s.camera_y - camera.y), float(l.range), tint(l.rgb, 1, gain * strength)});
        };
        for (const auto& l : b.lights) if (l.passing) glow(l, b, 1);
        if (t < 1) for (const auto& l : a.lights) if (l.passing && std::ranges::none_of(b.lights, [&](const Light& o) { return o.slot == l.slot; })) glow(l, a, 1 - t); // dies down
    }
    const auto light_up = [&](SpriteDraw d) {       // the same picture once more, as bright as the light makes it
        for (const Glow& g : glows) {
            const float reach = g.range * 5;
            Rect r{int(std::floor(g.x - reach)), int(std::floor(g.y - reach)), 0, 0};
            int x1 = int(std::ceil(g.x + reach)), y1 = int(std::ceil(g.y + reach));
            if (d.clip.w) { r.x = std::max(r.x, d.clip.x); r.y = std::max(r.y, d.clip.y); x1 = std::min(x1, d.clip.x + d.clip.w); y1 = std::min(y1, d.clip.y + d.clip.h); }
            r.w = x1 - r.x; r.h = y1 - r.y;
            if (r.w <= 0 || r.h <= 0 || float(x1) <= d.dest.x || float(y1) <= d.dest.y || float(r.x) >= d.dest.x + d.dest.w || float(r.y) >= d.dest.y + d.dest.h) continue;
            SpriteDraw e = d;
            e.clip = r; e.blend = Blend::Additive; e.color = g.color;
            e.light_x = g.x; e.light_y = g.y; e.light_range = g.range;
            draws_.push_back(e);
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
    for (size_t i = 0, n_tiles = draws_.size(); i < n_tiles && !glows.empty(); ++i) light_up(draws_[i]);

    // Objects: where they stand is interpolated, not the corners of their pictures, which differ from phase to phase.
    // Shadows stay on the floor when their object jumps.
    const auto base = [](const Sprite& s, const Scene& of) { return s.image->shadow ? Point{double(s.anchor_x + of.camera_x), double(s.anchor_y + of.camera_y)} : Point{double(s.foot_x + of.camera_x), double(s.foot_y + of.camera_y)}; };
    std::map<std::tuple<int, uint32_t, bool>, Point> before;
    if (settings_.smooth_motion && t < 1)
        for (const auto& s : a.sprites) if (s.object >= 0) before[{s.object, s.serial, s.image->shadow}] = base(s, a);
    const auto contact = [&](const Sprite& s, Point by) { // dark where a figure touches the floor, less when it is in the air
        const auto body = std::ranges::find_if(b.sprites, [&](const Sprite& o) { return o.object == s.object && !o.image->shadow && !o.image->scenery; });
        if (body == b.sprites.end() || body->mix != Mix::Opaque) return;
        const double height = std::max(0, s.anchor_y - s.foot_y), w = std::min(body->image->w * 0.55, 60.0), h = w * 0.45;
        const double strength = settings_.contact_shadows / 100.0 * std::clamp(1 - height / 40, 0.0, 1.0);
        if (strength <= 0) return;
        if (!blob_) {
            constexpr int n = 64;
            std::vector<uint32_t> px(n * n);
            for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
                const double d = std::hypot(x + 0.5 - n / 2, y + 0.5 - n / 2) / (n / 2), v = std::clamp(1 - d, 0.0, 1.0);
                px[size_t(y * n + x)] = uint32_t(v * v * (3 - 2 * v) * 255 + 0.5) << 24;
            }
            blob_ = c.create_texture(n, n, PixelFormat::RGBA8, false);
            c.update_texture(blob_, {0, 0, n, n}, px.data(), n * 4);
        }
        SpriteDraw d;
        d.texture = blob_; d.source = {0, 0, 64, 64}; d.blend = Blend::Multiply;
        d.dest = {float(s.anchor_x + by.x - w / 2), float(s.anchor_y + by.y - h / 2), float(w), float(h)};
        d.color = uint32_t(strength * 255 + 0.5) << 24;
        draws_.push_back(d);
    };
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
            if (const auto it = before.find({s.object, s.serial, s.image->shadow}); it != before.end()) {
                const Point to = base(s, b);
                if (std::abs(to.x - it->second.x) < kJump && std::abs(to.y - it->second.y) < kJump)
                    shift[i] = {snap(view.x + (it->second.x - to.x) * (1 - t)), snap(view.y + (it->second.y - to.y) * (1 - t))};
            }
        }
        add(s, s.x + shift[i].x, s.y + shift[i].y, clip);
        if (s.image->scenery) light_up(SpriteDraw(draws_.back()));
        if (s.image->shadow && s.object >= 0 && settings_.contact_shadows > 0) contact(s, shift[i]);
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
