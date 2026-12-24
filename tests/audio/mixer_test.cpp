#include "audio/mixer.h"
#include <SDL3/SDL.h>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <gtest/gtest.h>
#include <numbers>
#include <thread>

using namespace ijh::audio;
namespace {
std::vector<uint8_t> bytes(const std::vector<int16_t>& v) { std::vector<uint8_t> out; for (const int16_t s : v) { out.push_back(uint8_t(s)); out.push_back(uint8_t(s >> 8)); } return out; }
struct Tone {
    std::vector<uint8_t> data;
    Voice voice;
    explicit Tone(const std::vector<int16_t>& samples, int channels = 1, Group group = Group::Effects) : data(bytes(samples)) {
        voice.data = data.data(); voice.bytes = uint32_t(data.size()); voice.format = {Mixer::kRate, channels, 16}; voice.rate = Mixer::kRate; voice.group = group; voice.playing = true;
    }
};
std::vector<float> mixed(Mixer& m, int frames) { std::vector<float> out(size_t(frames) * 2); m.mix(out.data(), frames); return out; }
float level(Mixer& m) { mixed(m, 64); return mixed(m, 64)[100]; } // after the fade
} // namespace

TEST(Mixer, SamplesPassUnchangedAfterTheFade) {
    std::vector<int16_t> s;
    for (int i = 0; i < 2000; ++i) { s.push_back(int16_t(i * 13 - 9000)); s.push_back(int16_t(9000 - i * 7)); }
    Tone t(s, 2);
    Mixer m;
    m.add(&t.voice);
    mixed(m, 500);
    const auto out = mixed(m, 500);
    for (size_t i = 0; i < 1000; ++i) ASSERT_NEAR(out[i], float(s[1000 + i]) / 32768, 1e-4) << i;
}
TEST(Mixer, GroupsHaveTheirOwnVolume) {
    const std::vector<int16_t> constant(200'000, 16384);
    for (const Group g : {Group::Effects, Group::Music, Group::Voice}) {
        Tone t(constant, 1, g);
        t.voice.plays = 0;
        Mixer m;
        m.add(&t.voice);
        EXPECT_NEAR(level(m), 0.5, 1e-4);
        m.set_volumes({.master = 50, .music = 10, .effects = 20, .voice = 30});
        EXPECT_NEAR(level(m), g == Group::Music ? 0.025 : g == Group::Effects ? 0.05 : 0.075, 1e-4);
        m.set_volumes({});
        m.set_guest_volume(g, 0.5f);
        EXPECT_NEAR(level(m), 0.25, 1e-4);
        m.set_guest_volume(g == Group::Voice ? Group::Music : Group::Voice, 0);
        EXPECT_NEAR(level(m), 0.25, 1e-4);
        m.set_guest_volume(g, 0);
        EXPECT_EQ(level(m), 0);
        EXPECT_TRUE(t.voice.playing) << "silence must not stop the clock of a sound";
    }
}
TEST(Mixer, PlaysCountsDownToTheEnd) {
    Tone t(std::vector<int16_t>(100, 8000));
    t.voice.plays = 3;
    Mixer m;
    m.add(&t.voice);
    int frames = 0;
    std::vector<int> seen;
    while (t.voice.playing && frames < 10'000) { if (seen.empty() || seen.back() != t.voice.plays) seen.push_back(t.voice.plays); mixed(m, 1); ++frames; }
    EXPECT_EQ(frames, 300);
    EXPECT_EQ(seen, (std::vector{3, 2, 1}));
    EXPECT_EQ(t.voice.position, 0);
    t.voice.plays = 0; t.voice.playing = true;                         // for ever
    for (int i = 0; i < 100; ++i) mixed(m, 77);
    EXPECT_TRUE(t.voice.playing); EXPECT_EQ(t.voice.plays, 0); EXPECT_LT(t.voice.position, 100);
}
TEST(Mixer, EndsExactlyWithinABlock) {
    Tone t(std::vector<int16_t>(100, 16384));
    Mixer m;
    m.add(&t.voice);
    const auto out = mixed(m, 150);
    EXPECT_GT(out[2 * 95], 0.2f);
    for (size_t i = 200; i < 300; ++i) ASSERT_EQ(out[i], 0);
    EXPECT_FALSE(t.voice.playing);
}
TEST(Mixer, LoopHasNoGapAndNoClick) {
    std::vector<int16_t> s; // ten whole periods
    for (int i = 0; i < 480; ++i) s.push_back(int16_t(16000 * std::sin(i * 2 * std::numbers::pi / 48)));
    Tone t(s);
    t.voice.plays = 0;
    Mixer m;
    m.add(&t.voice);
    mixed(m, 480);
    const auto out = mixed(m, 4800);
    for (int i = 0; i < 4800; ++i) ASSERT_NEAR(out[size_t(i) * 2], 16000.0 / 32768 * std::sin(i * 2 * std::numbers::pi / 48), 2e-3) << i;
}
TEST(Mixer, VolumeChangesFade) {
    Tone t(std::vector<int16_t>(100'000, 16384));
    Mixer m;
    m.add(&t.voice);
    float last = 0, step = 0;
    const auto run = [&] { for (int block = 0; block < 4; ++block) { const auto out = mixed(m, 256); for (size_t i = 0; i < 256; ++i) { step = std::max(step, std::abs(out[i * 2] - last)); last = out[i * 2]; } } };
    run(); EXPECT_NEAR(last, 0.5, 1e-3);
    { const auto l = m.lock(); t.voice.gain = 0.1f; }
    run(); EXPECT_NEAR(last, 0.05, 1e-3);
    { const auto l = m.lock(); t.voice.left = 0; }
    const auto out = mixed(m, 256);
    EXPECT_NEAR(out[510], 0, 1e-3); EXPECT_NEAR(out[511], 0.05, 1e-3);
    EXPECT_LT(step, 0.5 / 256 * 1.1) << "a jump is heard as a click";
}
TEST(Mixer, OtherRatesAndEightBits) {
    std::vector<uint8_t> data;
    for (int i = 0; i < 11025; ++i) data.push_back(uint8_t(128 + 100 * std::sin(i * 2 * std::numbers::pi * 441 / 11025)));
    Voice v;
    v.data = data.data(); v.bytes = uint32_t(data.size()); v.format = {11025, 1, 8}; v.rate = 11025; v.playing = true;
    Mixer m;
    m.add(&v);
    mixed(m, 4800);
    const auto out = mixed(m, 4800);
    int crossings = 0;
    for (size_t i = 1; i < 4800; ++i) { crossings += (out[i * 2] >= 0) != (out[i * 2 - 2] >= 0); EXPECT_EQ(out[i * 2], out[i * 2 + 1]); }
    EXPECT_NEAR(crossings, 88, 2);                                    // 441 Hz for a tenth of a second
    mixed(m, 48000 - 9600 + 10);
    EXPECT_FALSE(v.playing);                                          // one second in all
}
TEST(Mixer, ManyLoudVoicesStayInRange) {
    std::vector<Tone> all;
    for (int i = 0; i < 16; ++i) all.emplace_back(std::vector<int16_t>(5000, int16_t(i % 2 ? 32767 : 30000)));
    Mixer m;
    for (auto& t : all) { t.voice.data = t.data.data(); m.add(&t.voice); }
    mixed(m, 100);
    for (const float v : mixed(m, 1000)) ASSERT_LE(v, 1.f);
    for (auto& t : all) m.remove(&t.voice);
    for (const float v : mixed(m, 100)) ASSERT_EQ(v, 0.f);
}
TEST(Mixer, EmptyVoiceIsHarmless) {
    Voice v;
    v.playing = true;
    Mixer m;
    m.add(&v);
    for (const float s : mixed(m, 100)) EXPECT_EQ(s, 0);
}

// ---- with SDL's silent device ---------------------------------------------------------------------------------------------
namespace {
bool advances(const Mixer& m) {
    const uint64_t before = m.mixed_frames();
    for (int ms = 0; ms < 120'000; ms += 5) { if (m.mixed_frames() > before + 1000) return true; std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
    return false;
}
struct Driver { explicit Driver(const char* name) { SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, name, SDL_HINT_OVERRIDE); } ~Driver() { SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE); } };
} // namespace
TEST(Device, OpensPausesAndCloses) {
    const Driver silent("dummy");
    Mixer m;
    std::string error;
    ASSERT_TRUE(m.open("", error)) << error;
    EXPECT_TRUE(advances(m));
    m.set_paused(true);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const uint64_t paused = m.mixed_frames();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_EQ(m.mixed_frames(), paused);
    m.set_paused(false);
    EXPECT_TRUE(advances(m));
    m.close();
    const uint64_t closed = m.mixed_frames();
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    EXPECT_EQ(m.mixed_frames(), closed);
    ASSERT_TRUE(m.open("a device that does not exist", error)) << error; // plays through the default one
    EXPECT_TRUE(advances(m));
}
TEST(Device, MissingDriverIsReported) {
    const Driver none("no such driver");
    Mixer m;
    std::string error;
    EXPECT_FALSE(m.open("", error));
    EXPECT_FALSE(error.empty());
    mixed(m, 100); // the program goes on without sound
    m.set_paused(true);
    m.close();
}
TEST(Device, LossOfTheChosenDeviceMovesToTheDefault) {
    const Driver silent("dummy");
    ASSERT_TRUE(SDL_InitSubSystem(SDL_INIT_AUDIO | SDL_INIT_EVENTS));
    int n = 0;
    SDL_AudioDeviceID* ids = SDL_GetAudioPlaybackDevices(&n);
    ASSERT_GT(n, 0);
    const SDL_AudioDeviceID chosen = ids[0];
    const std::string name = SDL_GetAudioDeviceName(chosen);
    SDL_free(ids);
    {
        Mixer m;
        std::string error;
        ASSERT_TRUE(m.open(name, error)) << error;
        ASSERT_TRUE(advances(m));
        SDL_Event e{};
        e.type = SDL_EVENT_AUDIO_DEVICE_REMOVED;
        e.adevice.which = chosen + 1000;                              // another one
        SDL_PushEvent(&e);
        EXPECT_TRUE(advances(m));
        e.adevice.which = chosen;
        SDL_PushEvent(&e);
        SDL_PushEvent(&e);
        EXPECT_TRUE(advances(m));
        m.set_paused(true); m.set_paused(false);
        EXPECT_TRUE(advances(m));
    }
    SDL_QuitSubSystem(SDL_INIT_AUDIO | SDL_INIT_EVENTS);
}
