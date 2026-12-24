#include "enhance/sources.h"
#include "core/log.h"
#include "enhance/key.h"
#include "formats/resources.h"
#include <algorithm>
#include <format>
#include <set>
#include <utility>

namespace ijh::enhance {
namespace {
using formats::Coding;
uint32_t from_565(uint16_t v) {
    const uint32_t r = v >> 11, g = v >> 5 & 63, b = v & 31;
    return (r << 3 | r >> 2) | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2) << 16 | 0xff000000u;
}
// What the program makes of a TGA pixel when it loads it (0x42ef50): the lowest bit of green stays clear.
uint16_t to_565(uint16_t v) { return uint16_t((v >> 10 & 31) << 11 | (v >> 5 & 31) << 6 | (v & 31)); }

struct Drawn { uint32_t type; const formats::Palette* palette; };
Drawn drawn(const formats::SpritePicture& p, const formats::Palette* palette) {
    uint32_t type = uint32_t(p.coding);
    if (p.coding == Coding::shadow && palette) type = 6; // the GAV loader (0x411704) does that to pictures of files with a palette
    return {type, type == 4 || type == 6 ? palette : nullptr};
}
} // namespace

uint64_t sprite_key(const formats::SpritePicture& p, const formats::Palette* palette) {
    if (p.coding == Coding::empty || p.width <= 0 || p.height <= 0) return 0;
    const Drawn d = drawn(p, palette);
    if ((d.type == 4 || d.type == 6) && !d.palette) return 0;
    const size_t bytes = d.type <= 2 ? size_t(p.width) * size_t(p.height) * 2 : p.data.size();
    if (bytes > p.data.size()) return 0;
    return picture_key(d.type, p.width, p.height, p.data.data(), bytes, d.palette ? d.palette->data() : nullptr, d.palette != nullptr);
}

std::optional<Source> sprite_source(const formats::SpritePicture& p, const formats::Palette* palette) {
    Source s;
    s.key = sprite_key(p, palette);
    if (!s.key) return std::nullopt;
    const Drawn d = drawn(p, palette);
    s.kind = d.type == 5 ? Kind::Shadow : Kind::Sprite;
    s.w = p.width; s.h = p.height;
    formats::SpritePicture picture = p;
    picture.coding = Coding(d.type);
    std::vector<formats::PixelRun> runs;
    std::string error;
    if (!formats::decode_runs(picture, runs, error)) return std::nullopt;
    s.pixels.resize(size_t(s.w) * size_t(s.h));
    for (const auto& run : runs) {
        uint32_t* out = &s.pixels[size_t(run.y) * size_t(s.w) + size_t(run.x)];
        for (int i = 0; i < run.count; ++i) {
            if (d.type == 5) out[i] = 0xff000000u;
            else if (d.palette) out[i] = formats::rgba_from_555((*d.palette)[run.pixels[i]]);
            else out[i] = from_565(uint16_t(run.pixels[2 * i] | run.pixels[2 * i + 1] << 8));
        }
    }
    return s;
}

std::shared_ptr<const LevelArt> LevelArt::load(const formats::GameFiles& files, std::string_view path, std::string& error) {
    const auto data = formats::load_level(files, path, error);
    if (!data) return nullptr;
    const formats::LevelMap* const map = data->level.map(0);
    if (!map || map->tile_width <= 0 || map->tile_height <= 0) { error = std::format("{}: no map", path); return nullptr; }
    auto art = std::make_shared<LevelArt>();
    LevelArt& a = *art;
    const int tw = map->tile_width, th = map->tile_height;
    a.number_ = uint16_t(data->level.id.value_or(0));
    a.w_ = map->pixel_width(); a.h_ = map->pixel_height();
    a.map_.assign(size_t(a.w_) * size_t(a.h_), 0);

    const auto add = [&](Item item) { if (a.index_.try_emplace(item.key, a.items_.size()).second) a.items_.push_back(item); };
    std::vector<uint64_t> keys(map->cells.size());
    std::vector<uint16_t> pixels;
    for (int cy = 0; cy < map->height; ++cy) for (int cx = 0; cx < map->width; ++cx) {
        const int cell = map->cell(cx, cy);
        if (cell < 1 || size_t(cell) > data->level.tiles.size()) continue;
        std::string problem; // a missing tile stays black, like in the original
        const auto tile = formats::load_picture(files, data->level.tiles[size_t(cell) - 1], problem);
        if (!tile) continue;
        pixels.resize(tile->pixels.size());
        std::ranges::transform(tile->pixels, pixels.begin(), to_565);
        // The program looks for the lowest bit of blue where it means the transparent colour (0x42f2bc).
        const uint32_t type = std::ranges::any_of(pixels, [](uint16_t v) { return v & 1; }) ? 2 : 1;
        const uint64_t key = picture_key(type, tile->width, tile->height, pixels.data(), pixels.size() * 2, nullptr, false);
        for (int y = 0; y < std::min(th, tile->height); ++y)
            std::copy_n(&pixels[size_t(y) * size_t(tile->width)], std::min(tw, tile->width), &a.map_[size_t(cy * th + y) * size_t(a.w_) + size_t(cx * tw)]);
        if (tile->width != tw || tile->height != th) continue;
        keys[size_t(cy) * size_t(map->width) + size_t(cx)] = key;
        add({key, Kind::Background, cx * tw, cy * th, tw, th, -1, false});
    }
    // A tile that is used in different surroundings has one picture in the game, so it cannot fit all of them.
    std::unordered_map<uint64_t, std::set<std::vector<uint64_t>>> places;
    for (int cy = 0; cy < map->height; ++cy) for (int cx = 0; cx < map->width; ++cx) {
        const uint64_t key = keys[size_t(cy) * size_t(map->width) + size_t(cx)];
        if (!key) continue;
        std::vector<uint64_t> around;
        for (int y = cy - 1; y <= cy + 1; ++y) for (int x = cx - 1; x <= cx + 1; ++x)
            around.push_back(x < 0 || y < 0 || x >= map->width || y >= map->height ? key : keys[size_t(y) * size_t(map->width) + size_t(x)]);
        places[key].insert(std::move(around));
    }
    for (Item& item : a.items_) item.alone = places[item.key].size() > 1;

    const auto cell = [&](int cx, int cy) { return cx >= 0 && cy >= 0 && cx < map->width && cy < map->height ? int16_t(map->cell(cx, cy)) : int16_t(0); };
    for (const auto& area : data->areas) {
        const auto& m = area.mask;
        const int w = m.right - m.left, h = m.bottom - m.top;
        if (!m.kind || w <= 0 || h <= 0 || w > 8192 || h > 8192 || m.left < 0 || m.top < 0 || m.rows.size() < size_t(h)) continue;
        bool whole = true;
        for (int y = 0; y < h && whole; ++y) {
            size_t at = m.rows[size_t(y)];
            for (int x = 0; x < w && whole; ) if (at < m.runs.size()) x += m.runs[at++]; else whole = false;
        }
        if (!whole) continue;
        const MaskShape shape{m.left, m.top, m.right, m.bottom, m.rows.data(), m.runs.data()};
        add({scenery_key(shape, tw, th, uint16_t(a.number_), cell), Kind::Scenery, m.left, m.top, w, h, int(a.masks_.size()), false});
        a.masks_.push_back({m.rows, m.runs});
    }
    return art;
}

std::shared_ptr<const LevelArt> LevelArt::load(const formats::GameFiles& files, int number, std::string& error) {
    for (const std::string& path : formats::find_levels(files)) {
        std::string problem;
        const auto level = formats::load_level(files, path, problem);
        if (level && level->level.id == number) return load(files, path, error);
    }
    error = std::format("there is no level {}", number);
    return nullptr;
}

std::shared_ptr<const LevelArt> LevelArts::get(int number) {
    std::lock_guard lock(mutex_);
    for (auto at = recent_.begin(); at != recent_.end(); ++at)
        if (at->first == number) { recent_.splice(recent_.begin(), recent_, at); return at->second; }
    std::string error;
    if (!std::exchange(opened_, true)) files_ = formats::GameFiles::open(game_dir_, error);
    auto art = files_ ? LevelArt::load(*files_, number, error) : nullptr;
    if (!art) log::warn(log::Cat::Resources, "the map of level {} is not available: {}", number, error);
    recent_.emplace_front(number, art);
    if (recent_.size() > 2) recent_.pop_back();
    return art;
}

const LevelArt::Item* LevelArt::find(uint64_t key) const {
    const auto found = index_.find(key);
    return found == index_.end() ? nullptr : &items_[found->second];
}

Source LevelArt::source(const Item& item) const {
    Source s{item.key, item.kind, item.w, item.h, {}, {}};
    const auto cut = [&](int x0, int y0, int w, int h, std::vector<uint32_t>& out) {
        out.resize(size_t(w) * size_t(h));
        for (int y = 0; y < h; ++y) {
            const uint16_t* row = &map_[size_t(std::clamp(y0 + y, 0, h_ - 1)) * size_t(w_)];
            for (int x = 0; x < w; ++x) out[size_t(y) * size_t(w) + size_t(x)] = from_565(row[std::clamp(x0 + x, 0, w_ - 1)]);
        }
    };
    cut(item.x, item.y, item.w, item.h, s.pixels);
    if (!item.alone) cut(item.x - kBorder, item.y - kBorder, item.w + 2 * kBorder, item.h + 2 * kBorder, s.context);
    if (item.mask < 0) return s;
    const Mask& m = masks_[size_t(item.mask)];
    for (int y = 0; y < item.h; ++y) {
        const uint8_t* run = &m.runs[m.rows[size_t(y)]];
        bool shown = true; // the program copies the map where it shows; hidden parts belong to what is behind
        for (int x = 0; x < item.w; shown = !shown) {
            const int n = *run++;
            if (!shown) for (int k = x; k < std::min(x + n, item.w); ++k) s.pixels[size_t(y) * size_t(item.w) + size_t(k)] &= 0xffffffu;
            x += n;
        }
    }
    return s;
}
} // namespace ijh::enhance
