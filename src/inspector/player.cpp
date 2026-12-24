#include "inspector/player.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>

namespace ijh::inspector {
void measure(Sound& s) {
    double sum = 0;
    int loudest = 0;
    s.peaks.clear();
    const size_t block = Sound::peak_frames * size_t(std::max(s.channels, 1));
    s.peaks.reserve(s.pcm.size() / block + 1);
    for (size_t i = 0; i < s.pcm.size(); i += block) {
        Sound::Peak peak{INT16_MAX, INT16_MIN};
        for (size_t k = i; k < std::min(i + block, s.pcm.size()); ++k) {
            const int16_t v = s.pcm[k];
            peak = {std::min(peak.low, v), std::max(peak.high, v)};
            sum += double(v) * v;
        }
        loudest = std::max({loudest, std::abs(int(peak.low)), std::abs(int(peak.high))});
        s.peaks.push_back(peak);
    }
    s.loudest = loudest / 32768.0;
    s.average = s.pcm.empty() ? 0 : std::sqrt(sum / double(s.pcm.size())) / 32768.0;
}

std::shared_ptr<const Sound> decode_wav(formats::Bytes data, std::string& error) {
    SDL_AudioSpec spec{};
    Uint8* raw = nullptr;
    Uint32 size = 0;
    SDL_IOStream* io = SDL_IOFromConstMem(data.data(), data.size());
    if (!io || !SDL_LoadWAV_IO(io, true, &spec, &raw, &size)) { error = SDL_GetError(); return nullptr; }
    auto sound = std::make_shared<Sound>();
    sound->rate = spec.freq;
    sound->channels = std::min(spec.channels, 2); // the mixer has no more
    sound->bits = int(SDL_AUDIO_BITSIZE(spec.format));
    sound->coding = SDL_AUDIO_ISFLOAT(spec.format) ? "floating point" : SDL_AUDIO_ISSIGNED(spec.format) ? "signed" : "unsigned";
    const SDL_AudioSpec wanted{SDL_AUDIO_S16, sound->channels, spec.freq};
    Uint8* converted = nullptr;
    int length = 0;
    const bool ok = SDL_ConvertAudioSamples(&spec, raw, int(size), &wanted, &converted, &length);
    SDL_free(raw);
    if (!ok) { error = SDL_GetError(); return nullptr; }
    sound->pcm.resize(size_t(length) / 2);
    std::copy_n(converted, sound->pcm.size() * 2, reinterpret_cast<Uint8*>(sound->pcm.data()));
    SDL_free(converted);
    measure(*sound);
    return sound;
}

bool Player::play(std::shared_ptr<const Sound> sound, double from, bool loop, std::string& error) {
    stop();
    if (!sound || sound->pcm.empty()) { error = "There is nothing to play."; return false; }
    if (!mixer_) {
        auto mixer = std::make_unique<audio::Mixer>();
        if (!mixer->open({}, error)) return false;
        mixer_ = std::move(mixer);
        set_volume(volume_);
    }
    sound_ = std::move(sound);
    voice_ = {};
    voice_.data = reinterpret_cast<const uint8_t*>(sound_->pcm.data());
    voice_.bytes = uint32_t(sound_->pcm.size() * 2);
    voice_.format = {sound_->rate, sound_->channels, 16};
    voice_.rate = sound_->rate;
    voice_.plays = loop ? 0 : 1;
    voice_.position = std::clamp(from * sound_->rate, 0.0, double(sound_->frames() - 1));
    voice_.playing = true;
    mixer_->add(&voice_);
    added_ = true;
    return true;
}
void Player::stop() {
    if (added_) mixer_->remove(&voice_);
    added_ = false;
    sound_.reset();
}
void Player::set_volume(int percent) {
    volume_ = percent;
    if (mixer_) mixer_->set_volumes({percent, 100, 100, 100});
}
bool Player::playing() {
    if (!added_) return false;
    const auto lock = mixer_->lock();
    return voice_.playing;
}
double Player::position() {
    if (!added_) return 0;
    const auto lock = mixer_->lock();
    return sound_->rate ? voice_.position / sound_->rate : 0;
}
} // namespace ijh::inspector
