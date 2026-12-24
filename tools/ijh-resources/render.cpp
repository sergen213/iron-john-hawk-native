#include "render.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <iostream>
#include <map>

namespace ijh::tool {
using namespace formats;
namespace {
constexpr uint32_t rgb(uint32_t r, uint32_t g, uint32_t b) { return r | g << 8 | b << 16 | 0xff000000u; }

struct Pen {
    Image& image;
    void dot(int x, int y, uint32_t color) const {
        if (x >= 0 && y >= 0 && x < image.width && y < image.height)
            image.rgba[static_cast<size_t>(y) * static_cast<size_t>(image.width) + static_cast<size_t>(x)] = color;
    }
    void line(Point a, Point b, uint32_t color) const { // two pixels thick, so that it survives scaling
        const int steps = std::max({std::abs(b.x - a.x), std::abs(b.y - a.y), 1});
        for (int i = 0; i <= steps; ++i) {
            const int x = a.x + (b.x - a.x) * i / steps, y = a.y + (b.y - a.y) * i / steps;
            dot(x, y, color);
            dot(x + 1, y, color);
            dot(x, y + 1, color);
        }
    }
    void polygon(const std::vector<Point>& points, int height, uint32_t color) const {
        for (size_t i = 0; i < points.size(); ++i) {
            const Point a = points[i], b = points[(i + 1) % points.size()];
            line({a.x, a.y - height}, {b.x, b.y - height}, color);
        }
    }
    void prism(const Area& area, uint32_t color) const {
        polygon(area.points, area.top, color);
        polygon(area.points, area.bottom, color & 0xff7f7f7fu);
        for (const Point p : area.points) line({p.x, p.y - area.top}, {p.x, p.y - area.bottom}, color & 0xff7f7f7fu);
    }
    void circle(Point center, int radius, uint32_t color) const {
        Point last{center.x + radius, center.y};
        for (int i = 1; i <= 48; ++i) {
            const double angle = i * 3.14159265358979 / 24;
            const Point next{center.x + static_cast<int>(std::lround(radius * std::cos(angle))), center.y + static_cast<int>(std::lround(radius * std::sin(angle)))};
            line(last, next, color);
            last = next;
        }
    }
    // Colours with some transparency are mixed.
    void picture(const Image& source, int left, int top) const {
        for (int y = 0; y < source.height; ++y)
            for (int x = 0; x < source.width; ++x) {
                const uint32_t color = source.rgba[static_cast<size_t>(y) * static_cast<size_t>(source.width) + static_cast<size_t>(x)];
                const int to_x = left + x, to_y = top + y;
                if (!(color >> 24) || to_x < 0 || to_y < 0 || to_x >= image.width || to_y >= image.height) continue;
                uint32_t& to = image.rgba[static_cast<size_t>(to_y) * static_cast<size_t>(image.width) + static_cast<size_t>(to_x)];
                to = color >> 24 == 255 ? color : mix(to, color);
            }
    }

private:
    static uint32_t mix(uint32_t below, uint32_t above) {
        const uint32_t alpha = above >> 24;
        uint32_t result = std::max(below >> 24, alpha) << 24;
        for (int shift : {0, 8, 16}) {
            const uint32_t a = above >> shift & 255, b = below >> shift & 255;
            result |= ((a * alpha + b * (255 - alpha)) / 255) << shift;
        }
        return result;
    }
};

std::optional<Image> sprite_sheet(const Sprite& sprite, const RenderOptions& options, std::string& error) {
    if (options.direction || options.frame) {
        auto frame = compose_frame(sprite, options.direction.value_or(0), options.frame.value_or(0), options.shadow, error);
        if (!frame) return std::nullopt;
        if (frame->image.rgba.empty()) { error = "this frame shows nothing"; return std::nullopt; }
        return std::move(frame->image);
    }
    std::vector<FrameImage> frames; // a row per direction, all origins at the same place of their cell
    int left = 0, top = 0, right = 1, bottom = 1;
    for (int d = 0; d < sprite.directions; ++d)
        for (int i = 0; i < sprite.frame_count; ++i) {
            auto frame = compose_frame(sprite, d, i, options.shadow, error);
            if (!frame) return std::nullopt;
            left = std::max(left, frame->origin_x);
            top = std::max(top, frame->origin_y);
            right = std::max(right, frame->image.width - frame->origin_x);
            bottom = std::max(bottom, frame->image.height - frame->origin_y);
            frames.push_back(std::move(*frame));
        }
    const int width = left + right, height = top + bottom;
    Image sheet{width * sprite.frame_count, height * sprite.directions, {}};
    if (int64_t{sheet.width} * sheet.height > int64_t{1} << 28) { error = "the sheet is too large, choose a frame"; return std::nullopt; }
    sheet.rgba.resize(static_cast<size_t>(sheet.width) * static_cast<size_t>(sheet.height));
    for (int d = 0; d < sprite.directions; ++d)
        for (int i = 0; i < sprite.frame_count; ++i) {
            const auto& frame = frames[static_cast<size_t>(d * sprite.frame_count + i)];
            Pen{sheet}.picture(frame.image, i * width + left - frame.origin_x, d * height + top - frame.origin_y);
        }
    return sheet;
}

void draw_objects(const GameFiles& files, const LevelData& data, Image& image) {
    std::map<std::string, std::optional<Sprite>> sprites;
    std::vector<const Placement*> order;
    for (const Placement& object : data.level.objects) order.push_back(&object);
    std::ranges::stable_sort(order, {}, &Placement::y); // what is further down on the floor is in front
    for (const Placement* object : order) {
        const ObjectHandle* handle = data.level.handle(object->handle);
        const auto action = handle ? resolve_action(*handle, object->action) : std::nullopt;
        if (!action) continue;
        auto [entry, added] = sprites.try_emplace(normalise_name(action->sprite));
        std::string error;
        if (added && !(entry->second = load_sprite(files, action->sprite, error))) std::cerr << error << '\n';
        if (!entry->second) continue;
        const Sprite& sprite = *entry->second;
        const int direction = object->direction < sprite.directions ? object->direction : 0;
        const int index = std::clamp(action->first + static_cast<int>(object->frame), 0, sprite.frame_count - 1);
        const auto frame = compose_frame(sprite, direction, index, true, error);
        if (!frame) { std::cerr << action->sprite << ": " << error << '\n'; continue; }
        Pen{image}.picture(frame->image, object->x - frame->origin_x, object->y - object->z - frame->origin_y);
    }
}

std::optional<Image> level_picture(const GameFiles& files, const std::string& path, const RenderOptions& options, std::string& error) {
    const auto data = load_level(files, path, error);
    if (!data) return std::nullopt;
    std::vector<std::string> problems;
    Image image = compose_map(files, data->level, problems);
    for (const auto& problem : problems) std::cerr << problem << '\n';
    if (image.rgba.empty()) { error = "there is no map to draw"; return std::nullopt; }
    const auto wanted = [&](std::string_view layer) { return options.layers.contains(layer); };
    if (!wanted("tiles")) std::ranges::fill(image.rgba, 0xff000000u);
    const Pen pen{image};
    if (wanted("masks")) {
        static constexpr uint32_t tints[] = {rgb(255, 80, 80), rgb(80, 255, 80), rgb(80, 120, 255), rgb(255, 255, 80), rgb(255, 80, 255), rgb(80, 255, 255)};
        std::vector<MaskRun> runs;
        for (size_t i = 0; i < data->areas.size(); ++i) {
            if (!decode_mask(data->areas[i].mask, runs)) { error = std::format("area {} has a damaged mask", i); return std::nullopt; }
            for (const MaskRun& run : runs)
                for (int x = run.x; x < run.x + run.count; ++x) {
                    if (x < 0 || run.y < 0 || x >= image.width || run.y >= image.height) continue;
                    uint32_t& to = image.rgba[static_cast<size_t>(run.y) * static_cast<size_t>(image.width) + static_cast<size_t>(x)];
                    to = (((to & 0xfefefe) >> 1) + ((tints[i % std::size(tints)] & 0xfefefe) >> 1)) | 0xff000000u;
                }
        }
    }
    if (wanted("objects")) draw_objects(files, *data, image);
    for (const Area& area : data->areas) {
        if (area.kind == Area::Kind::solid && wanted("solids")) pen.prism(area, rgb(255, 64, 64));
        if (area.kind == Area::Kind::trigger && wanted("triggers")) pen.prism(area, rgb(64, 255, 64));
        if (area.kind == Area::Kind::light && wanted("lights")) pen.prism(area, rgb(255, 255, 64));
    }
    if (wanted("lights"))
        for (const PointLight& light : data->level.lights) {
            const Point center{light.x, light.y - light.z};
            for (int radius : {2, 4, 6, light.range}) pen.circle(center, radius, rgb(255, 255, 160));
        }
    if (wanted("paths"))
        for (const PathPoint& point : data->paths) {
            const Point at{point.x, point.y - point.z};
            for (int radius : {2, 4}) pen.circle(at, radius, rgb(64, 255, 255));
            for (const uint16_t link : point.links)
                if (const PathPoint& other = data->paths[link]; link > &point - data->paths.data()) pen.line(at, {other.x, other.y - other.z}, rgb(64, 200, 255));
        }
    if (const LevelMap* map = data->level.map(0); map && wanted("edges"))
        for (const MapEdge& edge : map_edges(*map)) {
            const bool upright = edge.side == MapEdge::Side::left || edge.side == MapEdge::Side::right;
            const int at = edge.at - (edge.side == MapEdge::Side::right || edge.side == MapEdge::Side::bottom ? 2 : 0);
            pen.line(upright ? Point{at, edge.from} : Point{edge.from, at}, upright ? Point{at, edge.to} : Point{edge.to, at}, rgb(255, 0, 255));
        }
    return image;
}
} // namespace

std::optional<Image> render(const GameFiles& files, const Resource& resource, const RenderOptions& options, std::string& error) {
    const auto data = files.read(resource.path);
    if (!data) { error = "cannot be read"; return std::nullopt; }
    switch (resource.type) {
    case ResourceType::picture: {
        const auto picture = parse_tga(*data, error);
        return picture ? std::optional(picture->to_image(true)) : std::nullopt;
    }
    case ResourceType::sprite: {
        const auto sprite = parse_gav(*data, error);
        return sprite ? sprite_sheet(*sprite, options, error) : std::nullopt;
    }
    case ResourceType::sprite_picture: {
        const auto picture = parse_rle(*data, error);
        if (picture && picture->coding == Coding::empty) error = "the file is empty";
        return picture && error.empty() ? to_image(*picture, nullptr, error) : std::nullopt;
    }
    case ResourceType::font: {
        const auto font = normalise_name(resource.path).ends_with(".yaf") ? parse_yaf(*data, error) : parse_fnt(*data, error);
        return font ? std::optional(font->to_image()) : std::nullopt;
    }
    case ResourceType::saved_game: break;
    case ResourceType::level:
    case ResourceType::text: {
        std::string path = normalise_name(resource.path);
        if (path.ends_with("\\level.y")) path.replace(path.size() - 1, 1, "txt");
        if (path.ends_with("\\level.txt")) return level_picture(files, path, options, error);
        break;
    }
    default: break;
    }
    error = std::format("cannot draw a resource of the type {}", type_name(resource.type));
    return std::nullopt;
}
} // namespace ijh::tool
