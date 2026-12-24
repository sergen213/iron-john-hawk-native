#pragma once
// Mixes PCM voices whose sample memory belongs to the caller.
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct SDL_AudioStream;
union SDL_Event;

namespace ijh::audio {
struct Format { int rate = 22050, channels = 1, bits = 16; };
enum class Group { Effects, Music, Voice };

struct Voice {
    // Set before add(), or through the Mixer's setters afterwards.
    const uint8_t* data = nullptr;
    uint32_t bytes = 0;
    Format format;
    Group group = Group::Effects;

    bool playing = false;
    int plays = 1;                  // how often in total; 0 = for ever. Counts down.
    double position = 0;            // frames
    int rate = 22050;
    float gain = 1, left = 1, right = 1;
    float ramp_left = 0, ramp_right = 0; // gains reached at the end of the previous block, to avoid clicks
};

class Mixer {
public:
    ~Mixer();
    bool open(const std::string& device_name, std::string& error); // empty = system default
    void close();
    struct Volumes { int master = 100, music = 100, effects = 100, voice = 100; }; // percent
    void set_volumes(const Volumes&);                              // the user's
    void set_guest_volume(Group, float);                           // the game's own master volume, 0 to 1
    void set_paused(bool);

    void add(Voice*);
    void remove(Voice*);                                           // afterwards the voice is never touched again
    std::unique_lock<std::mutex> lock() { return std::unique_lock(mutex_); }
    void mix(float* stereo, int frames);                           // for tests and the device callback
    int output_rate() const { return kRate; }
    uint64_t mixed_frames() const { return mixed_; }
    static constexpr int kRate = 48000;
private:
    static void feed(void*, SDL_AudioStream*, int additional, int total);
    std::mutex mutex_;
    std::vector<Voice*> voices_;
    std::vector<float> block_;
    static bool device_event(void* self, SDL_Event*); // a chosen device that disappears is replaced by the default one
    std::mutex device_mutex_;                         // stream_ and device_; never taken by the audio callback
    SDL_AudioStream* stream_ = nullptr;
    uint32_t device_ = 0;                             // chosen physical device; 0 = SDL follows the default itself
    bool paused_ = false;
    std::array<float, 3> volumes_{1, 1, 1}, guest_volumes_{1, 1, 1};
    std::atomic<uint64_t> mixed_{0};
};
} // namespace ijh::audio
