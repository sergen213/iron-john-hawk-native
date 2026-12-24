#pragma once
#include "formats/bytes.h"
#include "formats/png.h"
#include <array>
#include <optional>
#include <vector>

namespace ijh::formats {
// All pictures of the game use 16-bit colour: red in bits 10-14, green in 5-9, blue in 0-4. Bit 15 has no meaning.
constexpr uint32_t rgba_from_555(uint16_t c) {
    const auto widen = [](uint32_t v) { return (v << 3) | (v >> 2); };
    return widen(c >> 10 & 31) | widen(c >> 5 & 31) << 8 | widen(c & 31) << 16 | 0xff000000u;
}
constexpr uint32_t rgba_from_565(uint16_t c) {
    const auto widen = [](uint32_t v) { return (v << 3) | (v >> 2); };
    return widen(c >> 11 & 31) | ((c >> 3 & 0xfcu) | (c >> 9 & 3u)) << 8 | widen(c & 31) << 16 | 0xff000000u;
}
constexpr uint16_t transparent_key = 0x001f; // full blue is not drawn

struct Tga {
    int width = 0, height = 0;
    int origin_x = 0, origin_y = 0;
    bool packed = false;
    std::vector<uint16_t> pixels; // top row first
    // Without the key a picture is a background, which the program copies as it is.
    Image to_image(bool use_key) const;
    bool has_key() const;
};
std::optional<Tga> parse_tga(Bytes, std::string& error);

using Palette = std::array<uint16_t, 256>;

// How the pixels of a sprite picture are stored; the numbers are those of the files.
enum class Coding : uint8_t {
    empty = 0,         // nothing is drawn
    opaque = 1,        // 16-bit rows
    keyed = 2,         // 16-bit rows with transparent_key
    runs16 = 3,        // runs of 16-bit colours
    runs8 = 4,         // runs of palette indices
    shadow = 5,        // runs without colour, the program darkens what is below
    runs8_regions = 6, // like runs8, and every run names the part of the body it belongs to (only the hero's sprites)
};

// A picture inside a GAV or RLE file. `data` points into the file.
struct SpritePicture {
    Coding coding = Coding::empty;
    int width = 0, height = 0;
    int origin_x = 0, origin_y = 0; // the point inside the picture that lies on the drawing position
    Bytes data;
};

// A horizontal run of visible pixels. `pixels` holds `count` palette indices (runs8 types) or 16-bit colours, none for shadows.
// A blended run has a single colour, which is mixed with what is below (only MISC\\DJSHADOW.RLE).
struct PixelRun {
    int x, y, count;
    uint8_t region;
    const uint8_t* pixels;
    bool blended = false;
};
// Replaces the contents of `runs`, sorted by row and then by column.
bool decode_runs(const SpritePicture&, std::vector<PixelRun>& runs, std::string& error);
// False for a shadow whose rows do not fit its width; decode_runs still gives what the program would draw.
bool shadow_is_sound(const SpritePicture&);

// Shadows become half-transparent black. runs8 pictures need the palette of their file.
std::optional<Image> to_image(const SpritePicture&, const Palette*, std::string& error);

// Header (36 bytes) and pixels of one sprite picture, as in GAV chunks and in whole RLE files.
bool read_sprite_picture(ByteReader&, SpritePicture&, std::string& error);
// RLE files hold a single picture. An empty file is valid and gives an empty picture.
std::optional<SpritePicture> parse_rle(Bytes, std::string& error);
} // namespace ijh::formats
