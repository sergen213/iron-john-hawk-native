#pragma once
#include "formats/picture.h"

namespace ijh::formats {
// Fonts have 128 glyphs of the same height in one strip of 16-bit pixels.
struct Font {
    struct Glyph { int x = 0, width = 0; };
    int height = 0, strip_width = 0;
    std::array<Glyph, 128> glyphs{};
    // height rows of strip_width. The program only tests for zero (nothing drawn) and uses the text colour of the moment.
    std::vector<uint16_t> pixels;
    Image to_image() const; // in the colours of the file
    int text_width(std::string_view) const; // characters above 127 have no glyph
};
std::optional<Font> parse_yaf(Bytes, std::string& error);
// prog.fnt: 8x8 glyphs, one bit per pixel, lowest bit left.
std::optional<Font> parse_fnt(Bytes, std::string& error);
} // namespace ijh::formats
