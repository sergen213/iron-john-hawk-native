// The enhanced picture, composed into a canvas that only remembers what it was asked to draw.
#include "app/scene_view.h"
#include "support/folder.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <gtest/gtest.h>
#include <map>
#include <thread>

using namespace ijh;
using app::SceneView;
using scene::Mix;
namespace {
class FakeCanvas final : public Canvas {
public:
    struct Image { int w = 0, h = 0; std::vector<uint32_t> pixels; };
    std::map<uint32_t, Image> textures, layers;
    std::vector<SpriteDraw> draws;                                    // of the last call
    uint32_t next = 1;
    TextureId create_texture(int w, int h, PixelFormat f, bool) override { EXPECT_EQ(f, PixelFormat::RGBA8); textures[next] = {w, h, std::vector<uint32_t>(size_t(w) * size_t(h))}; return next++; }
    void update_texture(TextureId id, Rect r, const void* pixels, size_t stride) override {
        ASSERT_TRUE(textures.contains(id));
        Image& i = textures[id];
        ASSERT_TRUE(r.x == 0 && r.y == 0 && r.w == i.w && r.h == i.h && stride == size_t(r.w) * 4);
        std::copy_n(static_cast<const uint32_t*>(pixels), i.pixels.size(), i.pixels.begin());
    }
    void destroy_texture(TextureId id) override { EXPECT_EQ(textures.erase(id), 1u); }
    LayerId create_layer(int w, int h, int scale) override { layers[next] = {w * scale, h * scale, {}}; return next++; }
    void destroy_layer(LayerId id) override { EXPECT_EQ(layers.erase(id), 1u); }
    void upload_layer(LayerId, Rect, const void*, size_t, PixelFormat, bool) override { ADD_FAILURE(); }
    void copy_layer(LayerId, int, int, LayerId, Rect) override { ADD_FAILURE(); }
    void draw(LayerId id, std::span<const SpriteDraw> d) override {
        EXPECT_TRUE(layers.contains(id));
        draws.assign(d.begin(), d.end());
        for (const auto& s : draws) EXPECT_TRUE(textures.contains(s.texture));
    }
    void present(std::span<const PresentQuad>) override {}
    void resize() override {}
    void set_vsync(bool) override {}
    std::vector<uint32_t> read_window(int&, int&) override { return {}; }
    std::vector<uint32_t> read_layer(LayerId, int&, int&) override { return {}; }
    RendererStats stats() const override { return {}; }
    bool lost() const override { return false; }

    std::vector<SpriteDraw> with(uint32_t color) const { // the draws of images of this colour
        std::vector<SpriteDraw> out;
        for (const auto& d : draws) { const auto& p = textures.at(d.texture).pixels; if (std::ranges::find(p, color) != p.end()) out.push_back(d); }
        return out;
    }
};

constexpr int64_t kStart = 1'000'000'000, kStep = 69'444'444, kReady = 10'000'000; // of the program's pictures
constexpr uint32_t kHero = 0xff0000aau, kShade = 0xff000000u, kTile = 0xff00aa00u, kTree = 0xffaa0000u, kText = 0xff112233u;
scene::ImagePtr image(uint32_t color, int w, int h, uint64_t key, bool shadow = false, bool scenery = false) {
    scene::Image i;
    i.w = w; i.h = h; i.key = key; i.shadow = shadow; i.scenery = scenery;
    i.rgba.assign(size_t(w) * size_t(h), color);
    return std::make_shared<scene::Image>(std::move(i));
}
const scene::ImagePtr hero_image = image(kHero, 30, 50, 1), hero_step = image(kHero, 44, 52, 2), shadow_image = image(kShade, 20, 10, 3, true), tree_image = image(kTree, 200, 200, 4, false, true), tile_image = image(kTile, 64, 32, 5);

// The hero stands at a place of the map; `lift` is how high he has jumped.
struct Moment { int camera_x = 0, camera_y = 0, hero_x = 300, hero_y = 200, lift = 0; uint32_t serial = 1; scene::ImagePtr picture = hero_image; };
std::shared_ptr<scene::Scene> taken(int number, const Moment& m) {
    auto s = std::make_shared<scene::Scene>();
    s->width = 640; s->height = 400; s->map_w = 2000; s->map_h = 2000; s->tile_w = 64; s->tile_h = 32;
    s->camera_x = m.camera_x; s->camera_y = m.camera_y; s->level = 0x00650001; s->time = kStart + number * kStep;
    for (int y = m.camera_y / 32; y * 32 < m.camera_y + 400; ++y) for (int x = m.camera_x / 64; x * 64 < m.camera_x + 640; ++x) {
        scene::Sprite t;
        t.image = tile_image; t.x = x * 64 - m.camera_x; t.y = y * 32 - m.camera_y; t.tile_x = x; t.tile_y = y;
        s->tiles.push_back(t);
    }
    scene::Sprite shadow, hero, tree;
    shadow.object = hero.object = 7; shadow.serial = hero.serial = m.serial;
    shadow.image = shadow_image; shadow.mix = Mix::Shadow;
    const int fx = m.hero_x - m.camera_x, floor = m.hero_y - m.camera_y;
    shadow.anchor_x = fx; shadow.anchor_y = floor; shadow.foot_x = fx; shadow.foot_y = floor - m.lift; shadow.x = fx - 10; shadow.y = floor - 5;
    hero.image = m.picture; hero.foot_x = fx; hero.foot_y = floor - m.lift; hero.anchor_x = fx; hero.anchor_y = floor - m.lift;
    hero.x = fx - m.picture->w / 2; hero.y = floor - m.lift - m.picture->h;
    tree.image = tree_image; tree.owner = 1; tree.x = 280 - m.camera_x; tree.y = 100 - m.camera_y;
    tree.clip_x = hero.x; tree.clip_y = hero.y; tree.clip_w = hero.image->w; tree.clip_h = hero.image->h;
    s->sprites = {shadow, hero, tree};
    return s;
}

class SceneViewTest : public testing::Test {
protected:
    Settings settings;
    Paths paths;
    test::Folder folder;
    FakeCanvas canvas;
    SceneViewTest() {
        settings.apply(Settings::Preset::Ultra);
        settings.background_upscaler = settings.sprite_upscaler = Upscaler::Off;
        settings.lighting = Level::Off; settings.shadows = Shadows::Original; settings.contact_shadows = 0;
        paths.cache = folder.path();
    }
    // The place of the hero's feet at `part` of the way from picture 0 to picture 1.
    struct Place { double x, y; };
    static Place feet(const FakeCanvas& c, int height = 50) { const auto d = c.with(kHero); EXPECT_EQ(d.size(), 1u); return d.empty() ? Place{} : Place{d[0].dest.x + d[0].dest.w / 2, d[0].dest.y + height}; }
    app::SceneFrame show(SceneView& v, double part, double scale = 4) { return v.draw(canvas, kStart + kStep + kReady + int64_t(part * double(kStep)), scale); }
};
} // namespace

TEST_F(SceneViewTest, PositionsBetweenTwoPictures) {
    SceneView v(settings, paths);
    EXPECT_FALSE(v.active());
    v.add(taken(0, {.hero_x = 300, .hero_y = 200}));
    v.add(taken(1, {.hero_x = 320, .hero_y = 208, .picture = hero_step})); // another phase of the walk, with another size
    EXPECT_TRUE(v.active());
    for (const auto& [part, x, y] : {std::tuple{0.0, 300, 200}, {0.25, 305, 202}, {0.5, 310, 204}, {1.0, 320, 208}, {5.0, 320, 208}}) {
        const auto f = show(v, part);
        EXPECT_NEAR(feet(canvas, 52).x, x, 0.01) << part; EXPECT_NEAR(feet(canvas, 52).y, y, 0.01) << part;
        EXPECT_EQ(f.moving, part < 1) << part;
        EXPECT_EQ(canvas.layers.at(f.layer).w, 640 * 4);
    }
    show(v, -0.5); // before the second picture is finished: the first one as it was
    EXPECT_NEAR(feet(canvas).x, 300, 0.01);
    v.release(canvas);
    EXPECT_TRUE(canvas.textures.empty()); EXPECT_TRUE(canvas.layers.empty());
}
TEST_F(SceneViewTest, CameraMovesTheWorldAndNotTheHeroInIt) {
    SceneView v(settings, paths);
    v.add(taken(0, {.camera_x = 100, .hero_x = 420}));
    v.add(taken(1, {.camera_x = 120, .hero_x = 440}));                // he walks, the camera follows
    show(v, 0.5);
    EXPECT_NEAR(feet(canvas).x, 320, 0.01);
    float nearest = 1e9;
    for (const auto& d : canvas.with(kTile)) nearest = std::min(nearest, std::abs(d.dest.x - (2 * 64 - 110)));
    EXPECT_NEAR(nearest, 0, 0.01) << "column 2 of the map at camera position 110";
    // Whole pixels only, when the setting says so.
    settings.camera = Camera::PixelPerfect;
    show(v, 0.33);
    for (const auto& d : canvas.draws) { EXPECT_EQ(d.dest.x, std::round(d.dest.x)); EXPECT_EQ(d.dest.y, std::round(d.dest.y)); }
    // The view is covered with tiles at every moment.
    settings.camera = Camera::Smooth;
    for (const double part : {0.0, 0.1, 0.77, 1.0}) {
        show(v, part);
        double covered = 0;
        for (const auto& d : canvas.with(kTile)) covered += std::max(0.0, std::min(640.0, double(d.dest.x + d.dest.w)) - std::max(0.0, double(d.dest.x))) * std::max(0.0, std::min(400.0, double(d.dest.y + d.dest.h)) - std::max(0.0, double(d.dest.y)));
        EXPECT_NEAR(covered, 640 * 400, 1) << part;
    }
    v.release(canvas);
}
TEST_F(SceneViewTest, TeleportsAndNewObjectsDoNotGlide) {
    const Moment before{.hero_x = 100};
    for (const auto& [what, after, glides] : {std::tuple{"a long step", Moment{.hero_x = 259}, true}, {"a teleport", Moment{.hero_x = 260}, false}, {"another object in the slot", Moment{.hero_x = 120, .serial = 2}, false}}) {
        SceneView v(settings, paths);
        v.add(taken(0, before)); v.add(taken(1, after));
        show(v, 0);
        EXPECT_NEAR(feet(canvas).x, glides ? before.hero_x : after.hero_x, 0.01) << what;
        v.release(canvas);
    }
    SceneView v(settings, paths);                                     // the camera cuts to another place
    v.add(taken(0, {.camera_x = 0, .hero_x = 300})); v.add(taken(1, {.camera_x = 700, .hero_x = 1000}));
    show(v, 0.5);
    EXPECT_NEAR(feet(canvas).x, 300, 0.01);
    v.release(canvas);
}
TEST_F(SceneViewTest, PausesAreNotMotion) {
    SceneView v(settings, paths);
    v.add(taken(0, {.hero_x = 300})); v.add(taken(1, {.hero_x = 310}));
    auto late = taken(60, {.hero_x = 320});                           // four seconds later
    v.add(late);
    const auto f = v.draw(canvas, late->time + kReady, 4);
    EXPECT_NEAR(feet(canvas).x, 320, 0.01);
    EXPECT_FALSE(f.moving);
    v.release(canvas);
}
TEST_F(SceneViewTest, SceneryIsClippedToTheSpriteItCovers) {
    SceneView v(settings, paths);
    v.add(taken(0, {.camera_x = 0, .hero_x = 300, .hero_y = 200})); v.add(taken(1, {.camera_x = 10, .hero_x = 321, .hero_y = 210}));
    for (const double part : {0.0, 0.25, 0.6, 1.0}) {
        show(v, part);
        const auto hero = canvas.with(kHero), tree = canvas.with(kTree);
        ASSERT_EQ(hero.size(), 1u); ASSERT_EQ(tree.size(), 1u);
        const Rect c = tree[0].clip; const RectF h = hero[0].dest;
        EXPECT_LE(float(c.x), h.x); EXPECT_LE(float(c.y), h.y); EXPECT_GE(float(c.x + c.w), h.x + h.w); EXPECT_GE(float(c.y + c.h), h.y + h.h);
        EXPECT_LT(float(c.w), h.w + 2.01f); EXPECT_LT(float(c.h), h.h + 2.01f);
        EXPECT_NEAR(tree[0].dest.x, 280 - 10 * part, 0.13);           // the tree itself stands on the map
        EXPECT_GT(&canvas.draws.back() + 1, &canvas.draws.front());
    }
    v.release(canvas);
}
TEST_F(SceneViewTest, ShadowStaysOnTheFloor) {
    SceneView v(settings, paths);
    v.add(taken(0, {.hero_x = 300, .lift = 0})); v.add(taken(1, {.hero_x = 310, .lift = 40}));
    show(v, 0.5);
    EXPECT_NEAR(feet(canvas).y, 180, 0.01);
    auto shadow = canvas.with(kShade);
    ASSERT_EQ(shadow.size(), 1u);
    EXPECT_NEAR(shadow[0].dest.x + 10, 305, 0.01); EXPECT_NEAR(shadow[0].dest.y + 5, 200, 0.01);
    EXPECT_EQ(shadow[0].blend, Blend::Multiply); EXPECT_EQ(shadow[0].color >> 24, 128u); // halves what is below, like the program
    settings.shadow_opacity = 50;
    show(v, 0.5);
    EXPECT_NEAR(canvas.with(kShade)[0].color >> 24, 64, 1);
    v.release(canvas);

    settings.shadows = Shadows::Soft;
    SceneView soft(settings, paths);
    soft.add(taken(0, {.hero_x = 300, .lift = 0})); soft.add(taken(1, {.hero_x = 310, .lift = 40}));
    show(soft, 0.5);
    const auto d = std::ranges::find(canvas.draws, Blend::Multiply, &SpriteDraw::blend);
    ASSERT_NE(d, canvas.draws.end());
    EXPECT_NEAR(d->dest.x + d->dest.w / 2, 305, 0.01); EXPECT_NEAR(d->dest.y + d->dest.h / 2, 200, 0.01);
    double darkness = 0;
    const auto& t = canvas.textures.at(d->texture);
    for (const uint32_t p : t.pixels) darkness += p >> 24;
    EXPECT_NEAR(darkness / 255 / 4, 20 * 10, 4) << "the blur keeps the amount of shadow";
    for (int x = 0; x < t.w; ++x) EXPECT_LE(t.pixels[size_t(x)] >> 24, 2u) << "cut off at the edge";
    soft.release(canvas);
}
TEST_F(SceneViewTest, ContactShadowFadesInTheAir) {
    settings.contact_shadows = 100;
    std::map<int, uint32_t> strength;
    for (const int lift : {0, 20, 60}) {
        SceneView v(settings, paths);
        v.add(taken(0, {.lift = lift}));
        show(v, 1);
        for (const auto& d : canvas.draws) if (d.blend == Blend::Multiply && canvas.textures.at(d.texture).w == 64) strength[lift] = d.color >> 24;
        v.release(canvas);
    }
    EXPECT_EQ(strength[0], 255u); EXPECT_NEAR(strength[20], 128, 1); EXPECT_FALSE(strength.contains(60) && strength[60]);
}
TEST_F(SceneViewTest, MapNarrowerThanTheView) { // the view stays as wide as the program's, so that its display has room
    auto s = taken(0, {});
    s->width = 1424; s->map_w = 1024; s->map_h = 400;
    std::erase_if(s->tiles, [](const scene::Sprite& t) { return t.tile_x >= 16; });
    for (auto& t : s->tiles) t.x += 200;                              // the program puts the camera left of the map
    s->camera_x = -200;
    SceneView v(settings, paths);
    v.add(s);
    const auto f = show(v, 1, 2.5);
    EXPECT_EQ(f.view_w, 1424); EXPECT_EQ(f.view_h, 400);
    EXPECT_EQ(canvas.layers.at(f.layer).w, 1424 * 3);                 // whole pixels: 3 for 2.5
    float left = 1e9, right = 0;
    for (const auto& d : canvas.with(kTile)) { left = std::min(left, d.dest.x); right = std::max(right, d.dest.x + d.dest.w); }
    EXPECT_EQ(left, 200); EXPECT_LE(right, 1224);
    show(v, 1, 1);
    EXPECT_EQ(canvas.layers.size(), 1u);
    v.release(canvas);
}
TEST_F(SceneViewTest, NewLevelStartsAfresh) {
    SceneView v(settings, paths);
    v.add(taken(0, {.hero_x = 300}));
    show(v, 1);
    auto s = taken(1, {.hero_x = 310});
    s->level = 0x00660001;
    s->tiles.resize(1);                                               // a map with a single tile
    v.add(s);
    show(v, 0);
    EXPECT_NEAR(feet(canvas).x, 310, 0.01) << "nothing glides over from the level before";
    EXPECT_EQ(canvas.with(kTile).size(), 1u);
    v.add(nullptr);
    EXPECT_FALSE(v.active());
    EXPECT_EQ(show(v, 1).layer, 0u);
    v.release(canvas);
}
TEST_F(SceneViewTest, OriginalMotionShowsEachPictureAsItIs) {
    settings.smooth_motion = false; settings.camera = Camera::Original;
    SceneView v(settings, paths);
    v.add(taken(0, {.camera_x = 0, .hero_x = 300})); v.add(taken(1, {.camera_x = 20, .hero_x = 340}));
    EXPECT_FALSE(show(v, 0.1).moving);
    EXPECT_NEAR(feet(canvas).x, 320, 0.01);
    v.release(canvas);
}
TEST_F(SceneViewTest, SoftCameraNeverLosesTheHeroAndArrives) {
    settings.camera_smoothing = 100;
    SceneView v(settings, paths);
    v.add(taken(0, {.camera_x = 0, .hero_x = 320}));
    v.draw(canvas, kStart + kReady, 4);
    double last = 320;
    int64_t now = 0;
    for (int n = 1; n <= 40; ++n) {
        const int x = std::min(n * 30, 600);
        v.add(taken(n, {.camera_x = x, .hero_x = 320 + x}));
        for (int part = 0; part < 4; ++part) {
            now = kStart + n * kStep + kReady + part * kStep / 4;
            v.draw(canvas, now, 4);
            EXPECT_NEAR(feet(canvas).x, 320, 40.3) << "a tenth of the view's height";
            EXPECT_NEAR(feet(canvas).x, last, 20) << "no jumps";
            last = feet(canvas).x;
        }
    }
    for (int64_t i = 1; i < 200; ++i) v.draw(canvas, now + i * 16'000'000, 4);
    EXPECT_NEAR(feet(canvas).x, 320, 0.26);
    EXPECT_FALSE(v.draw(canvas, now + 200 * 16'000'000ll, 4).moving);
    v.release(canvas);
}
TEST_F(SceneViewTest, DisplayIsOnTopAndNeverStale) {
    const auto with_text = [](uint32_t color, int number) {
        auto s = taken(number, {});
        s->overlay = {10, 20, 8, 4, std::vector<uint32_t>(32, color)};
        return s;
    };
    SceneView v(settings, paths);
    v.add(with_text(kText, 0));
    show(v, 1);
    ASSERT_EQ(canvas.with(kText).size(), 1u);
    EXPECT_EQ(canvas.draws.back().texture, canvas.with(kText)[0].texture);
    EXPECT_EQ(canvas.draws.back().dest.x, 10); EXPECT_EQ(canvas.draws.back().dest.w, 8);
    // Scenes come and go in the same memory, so an address does not tell two of them apart.
    for (uint32_t i = 1; i <= 20; ++i) {
        v.add(nullptr);
        v.add(with_text(kText + i, int(i)));
        v.draw(canvas, kStart + int64_t(i) * kStep + kReady, 4);
        EXPECT_EQ(canvas.with(kText + i).size(), 1u) << i;
    }
    v.release(canvas);
}
TEST_F(SceneViewTest, LightsOnlyWhenWanted) {
    auto a = taken(0, {}), b = taken(1, {});
    for (auto& s : {a, b}) s->lights = {{.slot = 1, .passing = false, .x = 50, .y = 50, .rgb = {255, 255, 255}, .range = 30}}; // painted into the map
    const auto lit = [&] { return std::ranges::count_if(canvas.draws, [](const SpriteDraw& d) { return d.light_range > 0; }); };
    settings.lighting = Level::High;
    { SceneView v(settings, paths); v.add(a); v.add(b); show(v, 0.5); EXPECT_EQ(lit(), 0); v.release(canvas); }
    a->lights.push_back({.slot = 2, .passing = true, .x = 300, .y = 220, .z = 20, .rgb = {255, 128, 0}, .range = 20});
    SceneView v(settings, paths);
    v.add(a); v.add(b);
    show(v, 0.5);                                                     // it went out and is still dying down
    ASSERT_GT(lit(), 0);
    uint32_t half = 0;
    for (const auto& d : canvas.draws) if (d.light_range > 0) {
        EXPECT_EQ(d.blend, Blend::Additive); EXPECT_EQ(d.light_x, 300); EXPECT_EQ(d.light_y, 200); EXPECT_EQ(d.light_range, 20);
        EXPECT_GE(d.clip.x, 200); EXPECT_LE(d.clip.x + d.clip.w, 400);
        half = d.color & 255;
    }
    v.draw(canvas, a->time + kReady, 4);
    for (const auto& d : canvas.draws) if (d.light_range > 0) { EXPECT_NEAR(d.color & 255, 0.8 * 255, 1.5); EXPECT_NEAR(half, 0.4 * 255, 1.5); }
    settings.lighting = Level::Off;
    show(v, 0.5);
    EXPECT_EQ(lit(), 0);
    v.release(canvas);
}
TEST_F(SceneViewTest, MixesAndMirrors) {
    auto s = taken(0, {});
    s->tiles.clear();
    auto& hero = s->sprites[1];
    hero.mirrored = true; hero.mix = Mix::Add; hero.light = {127, 255, 63};
    s->sprites.push_back(hero);
    s->sprites.back().mix = Mix::Half; s->sprites.back().mirrored = false; s->sprites.back().scan_row = 5;
    SceneView v(settings, paths);
    v.add(s);
    show(v, 1);
    const auto d = canvas.with(kHero);
    ASSERT_EQ(d.size(), 3u);
    EXPECT_EQ(d[0].blend, Blend::Additive); EXPECT_LT(d[0].source.w, 0);
    EXPECT_NEAR(d[0].color & 255, 128, 1); EXPECT_NEAR(d[0].color >> 8 & 255, 255, 1); EXPECT_NEAR(d[0].color >> 16 & 255, 64, 1);
    EXPECT_EQ(d[1].blend, Blend::Alpha); EXPECT_EQ(d[1].color >> 24, 128u);
    EXPECT_EQ(d[2].source.y, 5); EXPECT_EQ(d[2].dest.h, 1); EXPECT_EQ(d[2].color & 255, 0u); // one row without red
    v.release(canvas);
}
TEST_F(SceneViewTest, EnlargedPicturesReplaceTheOriginals) {
    settings.background_upscaler = Upscaler::Smooth; settings.sprite_upscaler = Upscaler::Xbrz; settings.upscale_factor = 3;
    auto s = taken(0, {});
    s->overlay = {10, 20, 80, 10, std::vector<uint32_t>(800, kText)};
    const auto enlarged = [&] {
        return std::ranges::all_of(canvas.draws, [&](const SpriteDraw& d) { const auto& t = canvas.textures.at(d.texture); return d.linear && std::abs(d.source.w) >= 3 * 20 && t.w == int(std::abs(d.source.w)) && t.w % 3 == 0; });
    };
    for (int run = 0; run < 2; ++run) {                               // the second time they come from the disk
        SceneView v(settings, paths);
        v.add(s);
        show(v, 1);
        const size_t drawn = canvas.draws.size();
        const RectF before = canvas.with(kHero).at(0).dest;
        for (int ms = 0; ms < 120'000 && !enlarged(); ++ms) { show(v, 1); std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
        ASSERT_TRUE(enlarged());
        EXPECT_EQ(canvas.draws.size(), drawn);
        const auto hero = canvas.with(kHero);
        ASSERT_EQ(hero.size(), 1u);
        EXPECT_EQ(canvas.textures.at(hero[0].texture).w, 90); EXPECT_EQ(hero[0].dest.x, before.x); EXPECT_EQ(hero[0].dest.w, before.w);
        EXPECT_EQ(canvas.draws.back().dest.w, 640) << "the display is enlarged as a whole";
        v.release(canvas);
        EXPECT_TRUE(canvas.textures.empty());
    }
}
TEST_F(SceneViewTest, MenusAreEnlargedToo) {
    settings.background_upscaler = Upscaler::Smooth; settings.upscale_factor = 2;
    SceneView v(settings, paths);
    std::vector<uint16_t> px(80 * 40, 0xf800);
    EXPECT_EQ(v.picture(canvas, px.data(), 80, 64, 40).texture, 0u);
    EXPECT_TRUE(v.picture_waits());
    SceneView::Enlarged e;
    for (int ms = 0; ms < 120'000 && !(e = v.picture(canvas, nullptr, 0, 64, 40)).texture; ++ms) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    ASSERT_NE(e.texture, 0u);
    EXPECT_EQ(e.w, 128); EXPECT_EQ(e.h, 80); EXPECT_FALSE(v.picture_waits());
    EXPECT_EQ(canvas.textures.at(e.texture).pixels[64 * 41], 0xff0000ffu);
    v.release(canvas);
}
