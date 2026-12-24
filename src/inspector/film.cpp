#include "inspector/film.h"
#include <cstring>

namespace ijh::inspector {
constexpr size_t keep_limit = 256u << 20;

std::shared_ptr<Film> Film::open(const std::filesystem::path& path, std::string& error) {
    auto film = std::make_shared<Film>();
    film->path_ = path;
    film->decoder_ = video::Smacker::open(path, error);
    if (!film->decoder_) return nullptr;
    film->frames_ = film->decoder_->frames();
    film->width_ = film->decoder_->width();
    film->height_ = film->decoder_->height();
    film->frame_ms_ = film->decoder_->frame_ms();
    film->kept_.resize(size_t(std::max(film->frames_, 0)));
    if (const auto& audio = film->decoder_->audio(); !audio.pcm.empty()) {
        auto sound = std::make_shared<Sound>();
        sound->rate = audio.rate;
        sound->channels = audio.channels;
        sound->bits = 16;
        sound->pcm = audio.pcm;
        measure(*sound);
        film->sound_ = std::move(sound);
    }
    return film;
}
QImage Film::frame(int index, const std::atomic<bool>& stop) {
    if (index < 0 || index >= frames_) return {};
    if (!kept_[size_t(index)].isNull()) return kept_[size_t(index)];
    if (decoder_ && decoder_->index() >= index) decoder_.reset(); // back to the start
    std::string error;
    if (!decoder_ && !(decoder_ = video::Smacker::open(path_, error))) return {};
    while (decoder_->index() < index && !stop) {
        if (!decoder_->next()) return {};
        QImage& image = kept_[size_t(decoder_->index())];
        const size_t bytes = size_t(width_) * size_t(height_);
        const bool room = kept_bytes_ + bytes <= keep_limit;
        if (!image.isNull() || (!room && decoder_->index() != index)) continue;
        QImage now(width_, height_, QImage::Format_Indexed8);
        QList<QRgb> colors(256);
        for (int i = 0; i < 256; ++i) colors[i] = qRgb(decoder_->palette()[size_t(i) * 3], decoder_->palette()[size_t(i) * 3 + 1], decoder_->palette()[size_t(i) * 3 + 2]);
        now.setColorTable(colors);
        for (int y = 0; y < height_; ++y) std::memcpy(now.scanLine(y), &decoder_->pixels()[size_t(y) * size_t(width_)], size_t(width_));
        if (!room) return now;
        image = std::move(now);
        kept_bytes_ += bytes;
    }
    return kept_[size_t(index)];
}
} // namespace ijh::inspector
