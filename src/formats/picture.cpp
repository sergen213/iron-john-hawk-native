#include "formats/picture.h"
#include <algorithm>
#include <cstdlib>
#include <format>

namespace ijh::formats {
namespace {
constexpr int max_side = 4096; // the largest picture of the game is 640x480
constexpr int max_origin = 0xffff;
constexpr uint16_t end_of_row = 0x29a;
constexpr uint32_t half_black = 0x80000000u;

uint16_t load16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }
bool valid_size(int64_t width, int64_t height) { return width > 0 && height > 0 && width <= max_side && height <= max_side; }

// 16-bit rows; for keyed pictures every stretch between two transparent pixels is a run.
bool raw_rows(const SpritePicture& p, std::vector<PixelRun>& runs) {
    const size_t stride = static_cast<size_t>(p.width) * 2;
    if (p.data.size() < stride * static_cast<size_t>(p.height)) return false;
    for (int y = 0; y < p.height; ++y) {
        const uint8_t* row = p.data.data() + stride * static_cast<size_t>(y);
        if (p.coding == Coding::opaque) { runs.push_back({0, y, p.width, 0, row}); continue; }
        for (int x = 0; x < p.width;) {
            if (load16(row + 2 * x) == transparent_key) { ++x; continue; }
            const int start = x;
            while (x < p.width && load16(row + 2 * x) != transparent_key) ++x;
            runs.push_back({start, y, x - start, 0, row + 2 * start});
        }
    }
    return true;
}

bool rows16(const SpritePicture& p, std::vector<PixelRun>& runs) {
    ByteReader in(p.data);
    for (int y = 0; y < p.height; ++y) {
        for (int x = 0;;) {
            const auto op = in.get<uint16_t>();
            if (op == end_of_row) break;
            const auto count = in.get<uint16_t>();
            // The program knows three more operations for adding and subtracting colours, which no file uses.
            if (!in.ok() || op > 2 || x + count > p.width) return false;
            if (op) {
                const Bytes pixels = in.take(op == 2 ? 2 : size_t{count} * 2);
                if (!in.ok()) return false;
                if (count) runs.push_back({x, y, count, 0, pixels.data(), op == 2});
            }
            x += count;
        }
    }
    return true;
}

bool rows8(const SpritePicture& p, std::vector<PixelRun>& runs) {
    ByteReader in(p.data);
    for (int y = 0; y < p.height; ++y) {
        for (int x = 0; x < p.width;) {
            const auto op = in.get<uint8_t>();
            if (op > 3 && p.coding != Coding::runs8_regions) return false;
            const int count = op & 1 ? in.get<uint16_t>() : in.get<uint8_t>();
            if (!in.ok() || x + count > p.width) return false;
            if (op & 2) {
                const Bytes pixels = in.take(static_cast<size_t>(count));
                if (!in.ok()) return false;
                if (count) runs.push_back({x, y, count, static_cast<uint8_t>(op >> 2), pixels.data()});
            }
            x += count;
        }
    }
    return true;
}

// A few shadows have rows that are too long. The program cuts them at the edge and stops when the data ends, and so does this.
void rows_shadow(const SpritePicture& p, std::vector<PixelRun>& runs) {
    ByteReader in(p.data);
    for (int y = 0; y < p.height; ++y) {
        for (int x = 0; x < p.width;) {
            if (in.left() < 2) return;
            x += in.get<uint8_t>();
            const int count = in.get<uint8_t>(), visible = std::min(count, p.width - x);
            if (visible > 0) runs.push_back({x, y, visible, 0, nullptr});
            x += count;
        }
    }
}
} // namespace

std::optional<Tga> parse_tga(Bytes data, std::string& error) {
    ByteReader in(data);
    const auto comment = in.get<uint8_t>(), color_map = in.get<uint8_t>(), type = in.get<uint8_t>();
    in.take(5);
    Tga tga;
    tga.origin_x = in.get<int16_t>();
    tga.origin_y = in.get<int16_t>();
    tga.width = in.get<uint16_t>();
    tga.height = in.get<uint16_t>();
    const auto depth = in.get<uint8_t>(), descriptor = in.get<uint8_t>();
    in.take(comment);
    if (!in.ok()) { error = "truncated TGA header"; return std::nullopt; }
    if (color_map || (type != 2 && type != 10) || depth != 16 || (descriptor & 0x30)) {
        error = std::format("unsupported TGA (type {}, {} bits, descriptor {:#x})", type, depth, descriptor);
        return std::nullopt;
    }
    if (!valid_size(tga.width, tga.height)) { error = std::format("bad TGA size {}x{}", tga.width, tga.height); return std::nullopt; }
    const auto width = static_cast<size_t>(tga.width), count = width * static_cast<size_t>(tga.height);
    tga.packed = type == 10;
    // A packet holds at most 128 pixels in 3 bytes, so a short file cannot ask for much memory.
    if (tga.packed ? count / 128 > in.left() : count * 2 > in.left()) { error = "truncated TGA"; return std::nullopt; }
    tga.pixels.resize(count);
    if (!tga.packed) {
        for (size_t y = static_cast<size_t>(tga.height); y-- > 0;)
            std::memcpy(&tga.pixels[y * width], in.take(width * 2).data(), width * 2);
        return tga;
    }
    for (size_t at = 0; at < count;) { // packets may continue in the next row
        const auto packet = in.get<uint8_t>();
        const size_t length = (packet & 0x7fu) + 1;
        const auto color = packet & 0x80 ? in.get<uint16_t>() : uint16_t{0};
        const Bytes literal = packet & 0x80 ? Bytes{} : in.take(length * 2);
        if (!in.ok() || length > count - at) { error = "damaged TGA packets"; return std::nullopt; }
        for (size_t i = 0; i < length; ++i, ++at) {
            const size_t row = static_cast<size_t>(tga.height) - 1 - at / width;
            tga.pixels[row * width + at % width] = packet & 0x80 ? color : load16(literal.data() + 2 * i);
        }
    }
    return tga;
}

Image Tga::to_image(bool use_key) const {
    Image image{width, height, std::vector<uint32_t>(pixels.size())};
    std::ranges::transform(pixels, image.rgba.begin(), [&](uint16_t c) { return use_key && c == transparent_key ? 0 : rgba_from_555(c); });
    return image;
}
bool Tga::has_key() const { return std::ranges::contains(pixels, transparent_key); }

bool shadow_is_sound(const SpritePicture& picture) {
    ByteReader in(picture.data);
    for (int y = 0; y < picture.height; ++y)
        for (int x = 0; x != picture.width;) {
            if (in.left() < 2) return false;
            x += in.get<uint8_t>();
            x += in.get<uint8_t>();
            if (x > picture.width) return false;
        }
    return true;
}

bool decode_runs(const SpritePicture& picture, std::vector<PixelRun>& runs, std::string& error) {
    runs.clear();
    bool ok = true;
    switch (picture.coding) {
    case Coding::empty: break;
    case Coding::opaque:
    case Coding::keyed: ok = raw_rows(picture, runs); break;
    case Coding::runs16: ok = rows16(picture, runs); break;
    case Coding::runs8:
    case Coding::runs8_regions: ok = rows8(picture, runs); break;
    case Coding::shadow: rows_shadow(picture, runs); break;
    }
    if (!ok) error = std::format("damaged pixel data (coding {}, {}x{})", static_cast<int>(picture.coding), picture.width, picture.height);
    return ok;
}

std::optional<Image> to_image(const SpritePicture& picture, const Palette* palette, std::string& error) {
    const bool indexed = picture.coding == Coding::runs8 || picture.coding == Coding::runs8_regions;
    if (indexed && !palette) { error = "picture needs a palette"; return std::nullopt; }
    std::vector<PixelRun> runs;
    if (!decode_runs(picture, runs, error)) return std::nullopt;
    Image image{picture.width, picture.height, {}};
    image.rgba.resize(static_cast<size_t>(image.width) * static_cast<size_t>(image.height));
    for (const PixelRun& run : runs) {
        uint32_t* out = &image.rgba[static_cast<size_t>(run.y) * static_cast<size_t>(image.width) + static_cast<size_t>(run.x)];
        for (int i = 0; i < run.count; ++i)
            out[i] = !run.pixels      ? half_black
                     : run.blended    ? (rgba_from_555(load16(run.pixels)) & 0xffffffu) | half_black
                     : rgba_from_555(indexed ? (*palette)[run.pixels[i]] : load16(run.pixels + 2 * i));
    }
    return image;
}

bool read_sprite_picture(ByteReader& in, SpritePicture& picture, std::string& error) {
    const auto coding = in.get<uint32_t>(), width = in.get<uint32_t>(), height = in.get<uint32_t>();
    picture.origin_x = in.get<int32_t>();
    picture.origin_y = in.get<int32_t>();
    in.take(12); // memory state of the tool that wrote the file
    const auto size = in.get<uint32_t>();
    picture.data = in.take(size);
    if (!in.ok()) { error = "truncated picture"; return false; }
    if (coding > 6) { error = std::format("unknown picture coding {}", coding); return false; }
    picture.coding = static_cast<Coding>(coding);
    if (picture.coding == Coding::empty) { picture.width = picture.height = 0; return true; }
    if (std::abs(int64_t{picture.origin_x}) > max_origin || std::abs(int64_t{picture.origin_y}) > max_origin) { error = "bad picture origin"; return false; }
    // Every row takes at least a byte, which bounds the memory that a small damaged file can ask for.
    if (!valid_size(width, height) || height > size) { error = std::format("bad picture size {}x{}", width, height); return false; }
    picture.width = static_cast<int>(width);
    picture.height = static_cast<int>(height);
    return true;
}

std::optional<SpritePicture> parse_rle(Bytes data, std::string& error) {
    SpritePicture picture;
    if (data.empty()) return picture;
    ByteReader in(data);
    if (!read_sprite_picture(in, picture, error)) return std::nullopt;
    return picture;
}
} // namespace ijh::formats
