#pragma once
// Sound for the sound and film pages, through the mixer of the game.
#include "audio/mixer.h"
#include "formats/bytes.h"
#include <QString>
#include <memory>
#include <vector>

namespace ijh::inspector {
struct Sound {
    int rate = 0, channels = 0, bits = 0; // as in the file
    QString coding;
    std::vector<int16_t> pcm;             // all channels in turn
    struct Peak { int16_t low = 0, high = 0; };
    std::vector<Peak> peaks;              // one per peak_frames
    static constexpr size_t peak_frames = 256;
    double loudest = 0, average = 0;      // 0 to 1; average is the root mean square
    size_t frames() const { return channels ? pcm.size() / size_t(channels) : 0; }
    double seconds() const { return rate ? double(frames()) / rate : 0; }
};
std::shared_ptr<const Sound> decode_wav(formats::Bytes, std::string& error);
void measure(Sound&); // fills peaks and loudness

class Player {
public:
    ~Player() { stop(); }
    bool play(std::shared_ptr<const Sound>, double from_seconds, bool loop, std::string& error); // opens the device on the first use
    void stop();
    void set_volume(int percent);
    bool playing();
    double position(); // seconds
private:
    std::unique_ptr<audio::Mixer> mixer_;
    audio::Voice voice_;
    std::shared_ptr<const Sound> sound_;
    int volume_ = 70;
    bool added_ = false;
};
} // namespace ijh::inspector
