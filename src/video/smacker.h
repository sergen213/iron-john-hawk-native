#pragma once
// Decodes Smacker films with FFmpeg into the 8-bit pictures and palettes the game expects.
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace ijh::video {
struct Audio { int rate = 0, channels = 0; std::vector<int16_t> pcm; };

class Smacker {
public:
    static std::unique_ptr<Smacker> open(const std::filesystem::path&, std::string& error);
    ~Smacker();
    int width() const { return width_; }
    int height() const { return height_; }
    int frames() const;
    double frame_ms() const { return frame_ms_; }
    const Audio& audio() const { return audio_; }
    // Decodes the next picture; false when it is damaged or there is none, in which case pixels() stays as it was.
    bool next();
    int index() const { return index_; }                       // of the current picture, -1 before the first
    const std::vector<uint8_t>& pixels() const { return pixels_; } // width * height palette indices
    const std::array<uint8_t, 768>& palette() const { return palette_; }
    bool palette_changed() const { return palette_changed_; }
private:
    Smacker();
    struct Codec;
    std::unique_ptr<Codec> codec_;
    int width_ = 0, height_ = 0, index_ = -1;
    double frame_ms_ = 100;
    Audio audio_;
    std::vector<uint8_t> pixels_;
    std::array<uint8_t, 768> palette_{};
    bool palette_changed_ = false;
};
} // namespace ijh::video
