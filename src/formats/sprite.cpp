#include "formats/sprite.h"
#include <algorithm>
#include <format>

namespace ijh::formats {
namespace {
bool chunk(ByteReader& in, std::string_view name, std::string& error, uint32_t* size = nullptr) {
    const size_t at = in.position();
    const auto found = in.tag();
    const auto length = in.get<uint32_t>();
    if (size) *size = length;
    if (in.ok() && found == name) return true;
    error = std::format("no {} chunk at {:#x}", name, at);
    return false;
}

FramePart read_part(ByteReader& in, std::string& error) {
    const Bytes record = in.take(18);
    ByteReader part(record);
    FramePart result;
    const auto kind = part.get<uint8_t>();
    if (!in.ok() || kind < 1 || kind > 4) { error = std::format("unknown frame part {}", kind); return result; }
    result.kind = static_cast<FramePart::Kind>(kind);
    switch (result.kind) {
    case FramePart::Kind::picture:
        result.mirrored = part.get<uint16_t>() & 2;
        result.x = part.get<int16_t>();
        result.y = part.get<int16_t>();
        result.picture = part.get<uint16_t>();
        break;
    case FramePart::Kind::sound:
        part.take(4);
        result.sound = ByteReader::c_string(part.take(13));
        result.sound.erase(result.sound.find_last_not_of(' ') + 1); // padded with spaces
        break;
    case FramePart::Kind::body:
        result.radius = part.get<uint16_t>();
        result.height = part.get<uint16_t>();
        break;
    case FramePart::Kind::point:
        result.id = part.get<uint16_t>();
        result.x = part.get<int16_t>();
        result.y = part.get<int16_t>();
        result.z = part.get<int16_t>();
        break;
    }
    return result;
}

bool read_pictures(ByteReader& in, std::vector<SpritePicture>& out, std::string& error) {
    if (!chunk(in, "GRPH", error)) return false;
    const auto count = in.get<uint16_t>();
    if (count > in.left() / 44) { error = "bad number of pictures"; return false; }
    out.resize(count);
    for (auto& picture : out)
        if (!chunk(in, "GRHD", error) || !read_sprite_picture(in, picture, error)) return false;
    return true;
}
} // namespace

std::optional<Sprite> parse_gav(Bytes data, std::string& error) {
    ByteReader in(data);
    Sprite s;
    uint32_t size = 0;
    if (!chunk(in, "GAVF", error, &size)) return std::nullopt;
    s.version = static_cast<int>(in.get<uint32_t>());
    s.stored_directions = in.get<uint16_t>();
    s.frame_count = in.get<uint16_t>();
    s.directions = s.stored_directions;
    if (s.directions == 16) { s.directions = 8; s.frame_count *= 2; }
    // Version 3 is older: the program still knows it, but no file uses it and its pictures are stored differently.
    if (!in.ok() || size != data.size() || (s.version != 4 && s.version != 5)) {
        error = std::format("bad GAV header (version {}, size {} of {})", s.version, size, data.size());
        return std::nullopt;
    }
    if (s.directions < 1 || s.directions > 8 || s.frame_count < 1 || s.frame_count >= 0x40) {
        error = std::format("bad GAV layout: {} directions, {} frames", s.stored_directions, s.frame_count);
        return std::nullopt;
    }
    s.frames.resize(static_cast<size_t>(s.directions * s.frame_count));
    for (auto& frame : s.frames) {
        if (!chunk(in, "FRAM", error)) return std::nullopt;
        const auto parts = in.get<uint16_t>();
        frame.move_x = in.get<int16_t>();
        frame.move_y = in.get<int16_t>();
        frame.move_z = in.get<int16_t>();
        if (parts > 8) { error = std::format("{} parts in one frame", parts); return std::nullopt; } // the program keeps 8
        for (int i = 0; i < parts; ++i) {
            if (!chunk(in, "FREL", error)) return std::nullopt;
            std::string problem;
            frame.parts.push_back(read_part(in, problem));
            if (!problem.empty()) { error = problem; return std::nullopt; }
        }
    }
    if (ByteReader peek = in; peek.tag() == "PALT") {
        if (!chunk(in, "PALT", error, &size)) return std::nullopt;
        const Bytes raw = in.take(sizeof(Palette));
        if (!in.ok() || size != sizeof(Palette)) { error = "bad palette"; return std::nullopt; }
        std::memcpy(s.palette.emplace().data(), raw.data(), raw.size());
    }
    if (!read_pictures(in, s.pictures, error)) return std::nullopt;
    for (const auto& frame : s.frames)
        for (const auto& part : frame.parts)
            if (part.kind == FramePart::Kind::picture && part.picture >= static_cast<int>(s.pictures.size())) {
                error = std::format("a frame uses picture {} of {}", part.picture, s.pictures.size());
                return std::nullopt;
            }
    if (s.version < 5 || in.left() == 0) return s;

    s.shadow_refs.resize(s.frames.size());
    if (ByteReader peek = in; peek.tag() == "SHDW") { // one picture per frame
        if (!chunk(in, "SHDW", error)) return std::nullopt;
        if (const auto count = in.get<uint16_t>(); count > in.left() / 50 || count < s.frames.size()) {
            error = std::format("{} shadows for {} frames", count, s.frames.size());
            return std::nullopt;
        }
        s.shadows.resize(s.frames.size());
        for (size_t i = 0; i < s.frames.size(); ++i) {
            if (!chunk(in, "SBMP", error) || !read_sprite_picture(in, s.shadows[i], error)) return std::nullopt;
            s.shadow_refs[i].picture = static_cast<int>(i);
            s.shadow_refs[i].x = in.get<int16_t>();
            s.shadow_refs[i].y = in.get<int16_t>();
            in.take(2);
        }
        if (!in.ok()) { error = "truncated shadows"; return std::nullopt; }
        return s;
    }
    if (!chunk(in, "SADW", error)) return std::nullopt; // a table, then the pictures
    if (const auto count = in.get<uint16_t>(); count < s.frames.size()) {
        error = std::format("{} shadows for {} frames", count, s.frames.size());
        return std::nullopt;
    } else {
        ByteReader table(in.take(size_t{count} * 8));
        for (auto& ref : s.shadow_refs) {
            table.take(2);
            ref.x = table.get<int16_t>();
            ref.y = table.get<int16_t>();
            ref.picture = table.get<uint16_t>();
        }
    }
    if (!in.ok() || !read_pictures(in, s.shadows, error)) { if (error.empty()) error = "truncated shadows"; return std::nullopt; }
    if (s.shadows.empty()) s.shadow_refs.clear(); // OBJECTS\FISHMON\BHT.GAV has a table but no pictures
    for (const auto& ref : s.shadow_refs)
        if (ref.picture >= static_cast<int>(s.shadows.size())) {
            error = std::format("a frame uses shadow {} of {}", ref.picture, s.shadows.size());
            return std::nullopt;
        }
    return s;
}

std::optional<FrameImage> compose_frame(const Sprite& sprite, int direction, int index, bool with_shadow, std::string& error) {
    if (direction < 0 || direction >= sprite.directions || index < 0 || index >= sprite.frame_count) {
        error = std::format("no frame {} in direction {}", index, direction);
        return std::nullopt;
    }
    struct Layer { const SpritePicture* picture; int left, top; bool mirrored; };
    std::vector<Layer> layers;
    const auto add = [&](const SpritePicture& picture, int x, int y, bool mirrored) {
        if (picture.coding != Coding::empty) layers.push_back({&picture, -x - picture.origin_x, -y - picture.origin_y, mirrored});
    };
    if (with_shadow && !sprite.shadow_refs.empty()) {
        const auto& ref = sprite.shadow_refs[static_cast<size_t>(direction * sprite.frame_count + index)];
        add(sprite.shadows[static_cast<size_t>(ref.picture)], ref.x, ref.y, false);
    }
    for (const auto& part : sprite.frame(direction, index).parts)
        if (part.kind == FramePart::Kind::picture)
            add(sprite.pictures[static_cast<size_t>(part.picture)], part.x, part.y, part.mirrored);
    FrameImage result;
    if (layers.empty()) return result;
    int left = layers[0].left, top = layers[0].top, right = left, bottom = top;
    for (const Layer& layer : layers) {
        left = std::min(left, layer.left);
        top = std::min(top, layer.top);
        right = std::max(right, layer.left + layer.picture->width);
        bottom = std::max(bottom, layer.top + layer.picture->height);
    }
    result.origin_x = -left;
    result.origin_y = -top;
    Image& out = result.image;
    out.width = right - left;
    out.height = bottom - top;
    if (int64_t{out.width} * out.height > 1 << 24) { error = "frame is too large"; return std::nullopt; }
    out.rgba.resize(static_cast<size_t>(out.width) * static_cast<size_t>(out.height));
    for (const Layer& layer : layers) {
        const auto image = to_image(*layer.picture, sprite.colors(), error);
        if (!image) return std::nullopt;
        for (int y = 0; y < image->height; ++y)
            for (int x = 0; x < image->width; ++x) {
                const auto color = image->rgba[static_cast<size_t>(y * image->width + (layer.mirrored ? image->width - 1 - x : x))];
                if (color >> 24)
                    out.rgba[static_cast<size_t>(layer.top - top + y) * static_cast<size_t>(out.width) +
                             static_cast<size_t>(layer.left - left + x)] = color;
            }
    }
    return result;
}
} // namespace ijh::formats
