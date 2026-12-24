#include "formats/font.h"
#include <algorithm>
#include <format>

namespace ijh::formats {
std::optional<Font> parse_yaf(Bytes data, std::string& error) {
    ByteReader in(data);
    Font font;
    font.height = in.get<uint8_t>();
    for (auto& glyph : font.glyphs) {
        glyph.width = in.get<uint8_t>();
        glyph.x = in.get<uint16_t>();
    }
    font.strip_width = in.get<uint16_t>();
    const size_t count = static_cast<size_t>(font.height) * static_cast<size_t>(font.strip_width);
    if (const Bytes raw = in.take(count * 2); in.ok() && count) {
        font.pixels.resize(count);
        std::memcpy(font.pixels.data(), raw.data(), raw.size());
    } else { error = "truncated font"; return std::nullopt; }
    for (size_t i = 0; i < font.glyphs.size(); ++i)
        if (font.glyphs[i].x + font.glyphs[i].width > font.strip_width) {
            error = std::format("glyph {} is outside the strip", i);
            return std::nullopt;
        }
    return font;
}

std::optional<Font> parse_fnt(Bytes data, std::string& error) {
    if (data.size() < 1024) { error = "truncated font"; return std::nullopt; }
    Font font;
    font.height = 8;
    font.strip_width = 1024;
    font.pixels.resize(8 * 1024);
    for (size_t i = 0; i < 128; ++i) {
        font.glyphs[i] = {static_cast<int>(i * 8), 8};
        for (size_t y = 0; y < 8; ++y)
            for (size_t x = 0; x < 8; ++x)
                if (data[i * 8 + y] >> x & 1) font.pixels[y * 1024 + i * 8 + x] = 0x7fff;
    }
    return font;
}

Image Font::to_image() const {
    Image image{strip_width, height, std::vector<uint32_t>(pixels.size())};
    std::ranges::transform(pixels, image.rgba.begin(), [](uint16_t c) { return c ? rgba_from_555(c) : 0; });
    return image;
}

int Font::text_width(std::string_view text) const {
    int width = 0;
    for (char c : text)
        if (static_cast<uint8_t>(c) < 128) width += glyphs[static_cast<uint8_t>(c)].width;
    return width;
}
} // namespace ijh::formats
