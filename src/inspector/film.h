#pragma once
// Random access to the frames of a film. The decoder only goes forward, so decoded frames are kept up to a limit.
#include "inspector/player.h"
#include "video/smacker.h"
#include <QImage>

namespace ijh::inspector {
class Film {
public:
    static std::shared_ptr<Film> open(const std::filesystem::path&, std::string& error);
    int frames() const { return frames_; }
    int width() const { return width_; }
    int height() const { return height_; }
    double frame_ms() const { return frame_ms_; }
    const std::shared_ptr<const Sound>& sound() const { return sound_; }
    // Null when the frame is damaged. Not for two threads at once.
    QImage frame(int index, const std::atomic<bool>& stop);
private:
    std::filesystem::path path_;
    std::unique_ptr<video::Smacker> decoder_;
    std::shared_ptr<const Sound> sound_;
    int frames_ = 0, width_ = 0, height_ = 0;
    double frame_ms_ = 100;
    std::vector<QImage> kept_; // by frame; null: not decoded or no room
    size_t kept_bytes_ = 0;
};
} // namespace ijh::inspector
