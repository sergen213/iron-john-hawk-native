#include "app/scene_view.h"
#include "enhance/key.h"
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

SceneView::SceneView(const Settings& s, const Paths& p) : settings_(s) {
    if (!s.enhanced || (s.background_upscaler == Upscaler::Off && s.sprite_upscaler == Upscaler::Off)) return;
    arts_ = std::make_unique<enhance::LevelArts>(s.game_dir);
    service_ = std::make_unique<enhance::Service>(enhance::Cache::folder_in(p.cache));
}
void SceneView::request(uint64_t key, enhance::Kind kind, int priority, bool keep, std::function<enhance::Source()> source) {
    if (!service_) return;
    const auto v = enhance::variant(kind, settings_);
    if (v.algorithm != Upscaler::Off) service_->request({key, v, priority, keep, std::move(source)});
}
void SceneView::take_results(Canvas& c) {
    if (!service_) return;
    enhance::Result r;
    for (size_t bytes = 0; bytes < (24u << 20) && service_->poll(r);) {   // spread large uploads over several pictures
        if (!r.picture) continue;
        const auto& p = *r.picture;
        bytes += p.bytes();
        if (r.key == display_.wanted) { put(c, display_, p); continue; }
        if (r.key == picture_.wanted) { put(c, picture_, p); continue; }
        Texture& t = textures_[r.key];
        if (t.id && t.factor == float(r.variant.factor)) continue;
        if (t.id) { c.destroy_texture(t.id); texture_bytes_ -= t.bytes; }
        t.used = frame_;
        t.id = c.create_texture(p.w, p.h, PixelFormat::RGBA8, false);
        c.update_texture(t.id, {0, 0, p.w, p.h}, p.pixels.data(), size_t(p.w) * 4);
        t.factor = float(r.variant.factor); t.bytes = p.bytes();
        texture_bytes_ += t.bytes;
    }
}
void SceneView::put(Canvas& c, Live& l, const enhance::Picture& p) {
    if (l.id && (l.w != p.w || l.h != p.h)) { c.destroy_texture(l.id); l.id = 0; }
    if (!l.id) { l.id = c.create_texture(p.w, p.h, PixelFormat::RGBA8, false); l.w = p.w; l.h = p.h; }
    c.update_texture(l.id, {0, 0, p.w, p.h}, p.pixels.data(), size_t(p.w) * 4);
    l.key = l.wanted;
}
SceneView::Enlarged SceneView::picture(Canvas& c, const uint16_t* pixels, int stride, int w, int h) {
    take_results(c);
    if (pixels && service_ && picture_.wanted == picture_.key) {          // one at a time; the caller tries again
        std::vector<uint32_t> px(size_t(w) * size_t(h));
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const uint32_t v = pixels[size_t(y) * size_t(stride) + size_t(x)], r = v >> 11, g = v >> 5 & 63, b = v & 31;
            px[size_t(y) * size_t(w) + size_t(x)] = 0xff000000u | (b << 3 | b >> 2) << 16 | (g << 2 | g >> 4) << 8 | (r << 3 | r >> 2);
        }
        if (const uint64_t key = enhance::hash(px.data(), px.size() * 4, uint64_t(w) << 32 | uint64_t(h)); key != picture_.key) {
            picture_.wanted = key;
            request(key, enhance::Kind::Background, 100, false, [key, w, h, px = std::move(px)] { return enhance::Source{key, enhance::Kind::Background, w, h, px, {}}; });
        }
    }
    return picture_.key ? Enlarged{picture_.id, picture_.w, picture_.h} : Enlarged{};
}
// Fire, explosions, shots: the mean colour of the bright part.
const SceneView::Shine& SceneView::shine(const Image& i, bool additive) {
    const auto [it, fresh] = shines_.try_emplace(i.key ^ uint64_t(additive));
    Shine& s = it->second;
    if (!fresh) return s;
    double sum[3] = {}, bright = 0, seen = 0;
    for (const uint32_t v : i.rgba) {
        if (!(v >> 24)) continue;
        const double r = v & 255, g = v >> 8 & 255, b = v >> 16 & 255, m = std::max({r, g, b});
        ++seen;
        if (!additive && (r < 230 || g < 120)) continue;                  // yellow to white
        const double weight = additive ? m / 255 : 1;
        bright += weight; sum[0] += r * weight; sum[1] += g * weight; sum[2] += b * weight;
    }
    if (seen < 12 || bright <= 0 || (!additive && bright < seen * 0.25)) return s;
    for (int k = 0; k < 3; ++k) s.rgb[size_t(k)] = uint8_t(sum[k] / bright);
    s.strength = float(std::clamp(bright / seen, 0.0, 1.0));
    return s;
}

void SceneView::add(ScenePtr s) {
    if (!s) { history_.clear(); eased_.set = false; display_.key = display_.wanted = 0; return; }
    if (!history_.empty() && (history_.back()->level != s->level || history_.back()->width != s->width)) { history_.clear(); eased_.set = false; }
    if (level_ != s->level) { tiles_.clear(); level_ = s->level; }
    for (const auto& q : s->tiles) tiles_[{q.tile_x, q.tile_y}] = q;
    // Ahead of the moment the picture is shown, so that new phases of an animation are ready by then.
    for (const auto* list : {&s->tiles, &s->sprites}) for (const auto& q : *list) if (!textures_.contains(q.image->key)) enlarge(*q.image, list == &s->tiles, int(s->level >> 16));
    history_.push_back(std::move(s));
    while (history_.size() > 4) history_.pop_front();
}

// The enlarged picture replaces the original one when it is ready. Pieces of the map need the pixels around them.
void SceneView::enlarge(const Image& i, bool tile, int level) {
    if (!service_ || (i.shadow && settings_.shadows == Shadows::Soft)) return;
    const auto kind = i.shadow ? enhance::Kind::Shadow : i.scenery ? enhance::Kind::Scenery : tile ? enhance::Kind::Background : enhance::Kind::Sprite;
    request(i.key, kind, tile ? 3 : i.scenery ? 1 : 2, true, [kind, level, arts = arts_.get(), key = i.key, w = i.w, h = i.h, px = i.rgba]() mutable {
        if (kind == enhance::Kind::Background || kind == enhance::Kind::Scenery)
            if (const auto art = arts->get(level)) if (const auto* item = art->find(key)) return art->source(*item);
        return enhance::Source{key, kind, w, h, std::move(px), {}};
    });
}
const SceneView::Texture& SceneView::texture(Canvas& c, const Image& i, bool tile) {
    Texture& t = textures_[i.key];
    t.used = frame_;
    if (!t.id && i.shadow && settings_.shadows == Shadows::Soft) upload_shadow(c, i, t);
    if (!t.id) {
        t.id = c.create_texture(i.w, i.h, PixelFormat::RGBA8, false);
        c.update_texture(t.id, {0, 0, i.w, i.h}, i.rgba.data(), size_t(i.w) * 4);
        t.factor = 1; t.bytes = i.rgba.size() * 4;
        texture_bytes_ += t.bytes;
        enlarge(i, tile, int(history_.back()->level >> 16));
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
    for (Live* l : {&display_, &picture_}) { if (l->id) c.destroy_texture(l->id); *l = {}; }
    if (blob_) c.destroy_texture(blob_);
    layer_ = 0; overlay_ = 0; blob_ = 0; overlay_of_ = nullptr;
}

SceneFrame SceneView::draw(Canvas& c, int64_t now, double scale) {
    SceneFrame out;
    if (history_.empty()) return out;
    ++frame_;
    take_results(c);
    // The newest picture whose time has come, and the one before it.
    const bool interpolate = settings_.smooth_motion || settings_.camera != Camera::Original;
    size_t n = history_.size() - 1;
    if (interpolate) while (n > 0 && history_[n]->time + kReady > now) --n;
    const Scene& b = *history_[n];
    const Scene& a = n > 0 ? *history_[n - 1] : b;
    double t = 1;
    if (const int64_t step = b.time - a.time; interpolate && &a != &b && step > 0 && step < kLongestStep) t = std::clamp(double(now - b.time - kReady) / double(step), 0.0, 1.0);
    out.moving = interpolate && (t < 1 || n + 1 < history_.size());

    out.view_w = b.width; out.view_h = b.height;
    const int k = std::clamp(int(std::ceil(scale - 0.01)), 1, 8);
    if (layer_ && (layer_w_ != out.view_w || layer_h_ != out.view_h || layer_scale_ != k)) { c.destroy_layer(layer_); layer_ = 0; }
    if (!layer_) { layer_ = c.create_layer(out.view_w, out.view_h, k); layer_w_ = out.view_w; layer_h_ = out.view_h; layer_scale_ = k; }
    out.layer = layer_;

    const double grid = settings_.camera == Camera::PixelPerfect ? 1 : k; // positions per game pixel
    const auto snap = [&](double v) { return std::round(v * grid) / grid; };
    Point camera{double(b.camera_x), double(b.camera_y)};
    if (settings_.camera != Camera::Original && std::abs(b.camera_x - a.camera_x) < kJump && std::abs(b.camera_y - a.camera_y) < kJump)
        camera = {snap(mix(a.camera_x, b.camera_x, t)), snap(mix(a.camera_y, b.camera_y, t))};
    // On top of that the picture may follow the program's camera softly. It stays within a tenth of the view, so the hero never
    // leaves the middle, and within the map; the program's own camera, which decides about the game, knows nothing of it.
    if (settings_.camera_smoothing > 0 && settings_.camera != Camera::Original) {
        const double tau = settings_.camera_smoothing / 100.0 * 0.35, dt = double(now - eased_.time) / 1e9, limit = out.view_h * 0.1;
        if (!eased_.set || dt < 0 || dt > 0.5 || std::abs(camera.x - eased_.x) > kJump || std::abs(camera.y - eased_.y) > kJump) { eased_.x = camera.x; eased_.y = camera.y; eased_.set = true; }
        const double k = 1 - std::exp(-std::max(dt, 0.0) / tau);
        eased_.x = std::clamp(mix(eased_.x, camera.x, k), camera.x - limit, camera.x + limit);
        eased_.y = std::clamp(mix(eased_.y, camera.y, k), camera.y - limit, camera.y + limit);
        eased_.time = now;
        out.moving |= std::abs(eased_.x - camera.x) > 0.05 || std::abs(eased_.y - camera.y) > 0.05;
        camera = {snap(eased_.x), snap(eased_.y)};
    }
    if (b.map_w < b.width) camera.x = -(b.width - b.map_w) / 2;           // a map narrower than the view stands in the middle
    const Point view{b.camera_x - camera.x, b.camera_y - camera.y};       // from b's screen coordinates to the ones shown

    draws_.clear();
    const auto add = [&](const Sprite& s, double x, double y, Rect clip) {
        const Texture& tex = texture(c, *s.image, s.tile_x >= 0);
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
        // What glows also lights the ground: everything that is added to the picture, and flashes that have just appeared.
        for (const auto& s : b.sprites) {
            if (s.image->scenery || s.image->shadow || s.object < 0 || (s.mix != Mix::Add && s.age > 3)) continue;
            const Shine& g = shine(*s.image, s.mix == Mix::Add);
            if (g.strength <= 0 || std::ranges::any_of(b.lights, [&](const Light& l) { return l.passing && std::hypot(l.x - s.x, l.y - l.z - s.y) < 60; })) continue;
            const float size = float(std::min(s.image->w, s.image->h));
            glows.push_back({float(s.x + s.image->w / 2 + b.camera_x - camera.x), float(s.y + s.image->h / 2 + b.camera_y - camera.y), std::clamp(size * 0.35f, 12.0f, 50.0f), tint(g.rgb, 1, gain * std::sqrt(g.strength))});
        }
        if (glows.size() > 12) glows.resize(12);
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

    // All tiles seen so far, not only b's: between two positions of the camera more of them show.
    for (const auto& [at, q] : tiles_) {
        const double x = at.first * b.tile_w - camera.x, y = at.second * b.tile_h - camera.y;
        if (x >= out.view_w || y >= out.view_h || x + b.tile_w <= 0 || y + b.tile_h <= 0) continue;
        Sprite plain = q;
        plain.mix = Mix::Opaque; plain.light = {255, 255, 255};
        add(plain, x, y, {});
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
        if (overlay_of_ != history_[n]) { c.update_texture(overlay_, {0, 0, o.w, o.h}, o.rgba.data(), size_t(o.w) * 4); overlay_of_ = history_[n]; }
        if (service_ && overlay_of_shown_ != history_[n] && display_.wanted == display_.key) {
            overlay_of_shown_ = history_[n];
            std::vector<uint32_t> px(size_t(b.width) * size_t(b.height));    // always the whole screen, so that nothing moves
            for (int y = 0; y < o.h; ++y) std::copy_n(&o.rgba[size_t(y) * size_t(o.w)], o.w, &px[size_t(y + o.y) * size_t(b.width) + size_t(o.x)]);
            if (const uint64_t key = enhance::hash(px.data(), px.size() * 4, 1); key != display_.key) {
                display_.wanted = key;
                request(key, enhance::Kind::Interface, 90, false, [key, w = b.width, h = b.height, px = std::move(px)] { return enhance::Source{key, enhance::Kind::Interface, w, h, px, {}}; });
            }
        }
        SpriteDraw d;
        const bool large = display_.id && display_.key;
        d.texture = large ? display_.id : overlay_;
        d.source = large ? RectF{0, 0, float(display_.w), float(display_.h)} : RectF{0, 0, float(o.w), float(o.h)};
        d.dest = large ? RectF{0, 0, float(b.width), float(b.height)} : RectF{float(o.x), float(o.y), float(o.w), float(o.h)};
        d.linear = large;
        draws_.push_back(d);
    }
    c.draw(layer_, draws_);
    evict(c);
    return out;
}
} // namespace ijh::app
