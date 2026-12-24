// The Miles functions. The output device stays closed: the tests ask the mixer for sound themselves, so nothing depends on time.
#include "win32/fixture.h"
#include "audio/mixer.h"
#include <chrono>
#include <cmath>
#include <thread>

using namespace ijh::test;
namespace {
constexpr uint32_t kDone = 2, kPlaying = 4, kStopped = 8;
std::string word(uint32_t v) { return {char(v), char(v >> 8)}; }
std::string dword(uint32_t v) { return word(v) + word(v >> 16); }
std::string wav(int16_t value, uint32_t frames, uint32_t rate = 48000, uint32_t channels = 1) {
    std::string data;
    for (uint32_t i = 0; i < frames * channels; ++i) data += word(uint16_t(value));
    return "RIFF" + dword(36 + uint32_t(data.size())) + "WAVEfmt " + dword(16) + word(1) + word(channels) + dword(rate) + dword(rate * channels * 2) + word(channels * 2) + word(16) + "data" + dword(uint32_t(data.size())) + data;
}
class Miles : public Win32 {
protected:
    void SetUp() override {
        Win32::SetUp();
        ijh::win32::set_volumes(100, 100, 100, 100);
        on_guest([] { miles("AIL_startup"); miles("AIL_set_digital_master_volume", {1, 127}); });
    }
    static float loudness(int frames = 256) { // of the last pair; the first block fades in
        std::vector<float> out(size_t(frames) * 2);
        ijh::win32::mixer().mix(out.data(), frames);
        return out[size_t(frames) * 2 - 2];
    }
    static uint32_t sample() { const uint32_t h = miles("AIL_allocate_sample_handle", {1}); miles("AIL_init_sample", {h}); return h; }
    static addr in_memory(const std::string& bytes) { const addr a = miles("AIL_mem_alloc_lock", {uint32_t(bytes.size())}); std::memcpy(ptr(a), bytes.data(), bytes.size()); return a; }
};
} // namespace

TEST_F(Miles, SamplePlaysAsOftenAsAsked) {
    on_guest([] {
        const addr file = in_memory(wav(16384, 1000));
        const uint32_t h = sample();
        ASSERT_EQ(miles("AIL_set_sample_file", {h, file, 0}), 1u);
        miles("AIL_set_sample_loop_count", {h, 3});
        EXPECT_EQ(miles("AIL_sample_status", {h}), kDone);
        miles("AIL_start_sample", {h});
        EXPECT_EQ(miles("AIL_sample_status", {h}), kPlaying);
        loudness(500); EXPECT_EQ(miles("AIL_sample_loop_count", {h}), 3u);
        loudness(1000); EXPECT_EQ(miles("AIL_sample_loop_count", {h}), 2u);
        loudness(1000); EXPECT_EQ(miles("AIL_sample_loop_count", {h}), 1u);
        EXPECT_EQ(miles("AIL_sample_status", {h}), kPlaying);
        loudness(600); EXPECT_EQ(miles("AIL_sample_status", {h}), kDone);
        miles("AIL_set_sample_loop_count", {h, 0});                   // for ever
        miles("AIL_start_sample", {h});
        for (int i = 0; i < 50; ++i) loudness(1000);
        EXPECT_EQ(miles("AIL_sample_status", {h}), kPlaying);
        miles("AIL_release_sample_handle", {h});
        EXPECT_EQ(loudness(), 0);
        miles("AIL_mem_free_lock", {file});
    });
}
TEST_F(Miles, StopResumeAndEnd) {
    on_guest([] {
        const addr file = in_memory(wav(16384, 48000));
        const uint32_t h = sample();
        miles("AIL_set_sample_file", {h, file, 0});
        miles("AIL_start_sample", {h});
        loudness(); EXPECT_NEAR(loudness(), 0.5f, 1e-3);
        miles("AIL_stop_sample", {h});
        EXPECT_EQ(miles("AIL_sample_status", {h}), kStopped); EXPECT_EQ(loudness(), 0);
        miles("AIL_resume_sample", {h});
        EXPECT_EQ(miles("AIL_sample_status", {h}), kPlaying);
        miles("AIL_end_sample", {h});
        EXPECT_EQ(miles("AIL_sample_status", {h}), kDone);
        miles("AIL_resume_sample", {h});                              // nothing was stopped
        EXPECT_EQ(miles("AIL_sample_status", {h}), kDone);
        miles("AIL_release_sample_handle", {h}); miles("AIL_mem_free_lock", {file});
    });
}
TEST_F(Miles, EachKindOfSoundHasItsVolume) {
    std::filesystem::create_directories(disc / "MUSIC");
    disc.put("MUSIC/Track02.WAV", wav(8192, 44100, 44100, 2));
    on_guest([] {
        const addr file = in_memory(wav(8192, 48000)), speech = in_memory(wav(8192, 48000).substr(44));
        const uint32_t effect = sample(), voice = sample();
        miles("AIL_set_sample_file", {effect, file, 0});
        miles("AIL_set_sample_type", {voice, 1, 0}); miles("AIL_set_sample_playback_rate", {voice, 48000});
        miles("AIL_set_sample_address", {voice, speech, 96000});
        const uint32_t cd = miles("AIL_redbook_open", {0});
        const Block start(4), end(4);
        miles("AIL_redbook_track_info", {cd, 2, start, end});
        EXPECT_EQ(end.as() - start.as(), 1000u);
        const auto play = [&](int which) {
            miles("AIL_end_sample", {effect}); miles("AIL_end_sample", {voice}); miles("AIL_redbook_stop", {cd});
            if (which == 0) miles("AIL_redbook_play", {cd, start.as(), end.as()});
            else miles("AIL_start_sample", {which == 1 ? effect : voice});
            loudness();
            return loudness();
        };
        for (int kind = 0; kind < 3; ++kind) {
            EXPECT_NEAR(play(kind), 0.25f, 1e-3) << kind;
            ijh::win32::set_volumes(50, kind == 0 ? 20 : 100, kind == 1 ? 20 : 100, kind == 2 ? 20 : 100);
            for (int k = 0; k < 3; ++k) EXPECT_NEAR(play(k), k == kind ? 0.025f : 0.125f, 1e-3) << k << " with " << kind;
            ijh::win32::set_volumes(100, 100, 100, 100);
        }
        miles("AIL_set_digital_master_volume", {1, 0});               // the program's own slider for effects does not touch the CD
        EXPECT_NEAR(play(0), 0.25f, 1e-3); EXPECT_EQ(play(1), 0); EXPECT_EQ(play(2), 0);
        miles("AIL_set_digital_master_volume", {1, 127});
        miles("AIL_set_sample_volume", {effect, 64}); EXPECT_NEAR(play(1), 0.25f * 64 / 127, 1e-3);
        miles("AIL_redbook_set_volume", {cd, 32}); EXPECT_NEAR(play(0), 0.25f * 32 / 127, 1e-3);
        miles("AIL_redbook_set_volume", {cd, 127}); miles("AIL_redbook_stop", {cd});
        EXPECT_EQ(miles("AIL_redbook_status", {cd}), 3u);
        miles("AIL_redbook_track_info", {cd, 3, start, end});
        EXPECT_EQ(start.as(), end.as()) << "a track that is not there has no length";
        EXPECT_EQ(miles("AIL_redbook_play", {cd, start.as(), end.as()}), 0u);
        for (const uint32_t h : {effect, voice}) miles("AIL_release_sample_handle", {h});
        for (const addr a : {file, speech}) miles("AIL_mem_free_lock", {a});
    });
}
TEST_F(Miles, FreedMemoryIsNoLongerPlayed) {
    on_guest([] {
        const addr file = in_memory(wav(16384, 48000));
        const uint32_t h = sample();
        miles("AIL_set_sample_file", {h, file, 0});
        miles("AIL_start_sample", {h});
        miles("AIL_mem_free_lock", {file});
        EXPECT_EQ(miles("AIL_sample_status", {h}), kDone); EXPECT_EQ(loudness(), 0);
        miles("AIL_release_sample_handle", {h});
    });
}
TEST_F(Miles, DamagedSoundsAreRefused) {
    on_guest([] {
        const std::string good = wav(1000, 100);
        std::vector<std::pair<const char*, std::string>> all{{"no RIFF", "x" + good.substr(1)}, {"no data", good.substr(0, 36)}, {"only a head", good.substr(0, 12)}};
        const auto with = [&](const char* what, size_t at, const std::string& s) { all.emplace_back(what, std::string(good).replace(at, s.size(), s)); };
        with("compressed", 20, word(2)); with("24 bit", 34, word(24)); with("no rate", 24, dword(0)); with("five channels", 22, word(5));
        with("chunk that ends before it begins", 16, dword(0xfffffff8)); with("chunk beyond the end", 16, dword(0x7ffffff0));
        const uint32_t h = sample();
        for (const auto& [what, bytes] : all) {
            const addr file = in_memory(bytes);
            EXPECT_EQ(miles("AIL_set_sample_file", {h, file, 0}), 0u) << what;
            EXPECT_NE(ref<char>(miles("AIL_last_error")), 0) << what;
            miles("AIL_mem_free_lock", {file});
        }
        const addr cut = in_memory(good.substr(0, 100));              // 28 of 100 frames are there
        ASSERT_EQ(miles("AIL_set_sample_file", {h, cut, 0}), 1u);
        miles("AIL_start_sample", {h});
        loudness(28);
        EXPECT_EQ(miles("AIL_sample_status", {h}), kDone);
        miles("AIL_mem_free_lock", {cut}); miles("AIL_release_sample_handle", {h});
    });
}
TEST_F(Miles, FilesAreReadWhole) {
    const std::string text(70'000, 'q');
    disc.put("SOUND/Gun.wav", text);
    on_guest([&] {
        const Block name("sound\\gun.wav  "), missing("sound\\none.wav");
        EXPECT_EQ(miles("AIL_file_size", {name}), text.size());
        const addr a = miles("AIL_file_read", {name, 0});
        ASSERT_NE(a, 0u);
        EXPECT_EQ(std::string_view(ptr<char>(a), text.size()), text);
        miles("AIL_mem_free_lock", {a});
        const Block own(text.size());
        EXPECT_EQ(miles("AIL_file_read", {name, own}), addr(own)); EXPECT_EQ(own.as<char>(text.size() - 1), 'q');
        EXPECT_EQ(miles("AIL_file_read", {missing, 0}), 0u); EXPECT_EQ(miles("AIL_file_size", {missing}), 0u);
    });
}
TEST_F(Miles, TimerRunsHoldsAndLocks) {
    const Block counter(4);
    const addr c = counter;
    const addr callback = code({0xff, 0x05, uint8_t(c), uint8_t(c >> 8), uint8_t(c >> 16), uint8_t(c >> 24), 0xc2, 4, 0}); // inc [counter]; ret 4
    using clock = std::chrono::steady_clock;
    const auto count = [&] { return std::atomic_ref(counter.as()).load(); };
    const auto reaches = [&](uint32_t n) { for (uint32_t ms = 0; ms < kPatience; ++ms) { if (count() >= n) return true; std::this_thread::sleep_for(std::chrono::milliseconds(1)); } return false; };
    on_guest([&] {
        const uint32_t timer = miles("AIL_register_timer", {callback});
        miles("AIL_set_timer_frequency", {timer, 200});
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        EXPECT_EQ(count(), 0u) << "not started yet";
        const uint64_t before = ijh::win32::clock_ticks();
        const auto start = clock::now();
        miles("AIL_start_timer", {timer});
        ASSERT_TRUE(reaches(60));
        // Never faster than asked, however late some ticks were.
        EXPECT_LE(count(), std::chrono::duration<double>(clock::now() - start).count() * 200 + 1);
        ijh::win32::wait_tick();
        EXPECT_GE(ijh::win32::clock_ticks() - before, 60u);
        EXPECT_NE(ijh::win32::tick_time(), 0);

        miles("AIL_lock");
        const uint32_t locked = count();
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        EXPECT_EQ(count(), locked);
        miles("AIL_unlock");
        ASSERT_TRUE(reaches(locked + 5));

        ijh::win32::hold_clock(true);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        const uint32_t held = count();
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        EXPECT_LE(count(), held + 1);                                 // one may have been under way
        ijh::win32::hold_clock(false);
        const uint32_t resumed = count();
        const auto again = clock::now();
        ASSERT_TRUE(reaches(resumed + 5));
        EXPECT_LE(count() - resumed, std::chrono::duration<double>(clock::now() - again).count() * 200 + 2) << "the held time must not be made up for";
        miles("AIL_release_timer_handle", {timer});
        ijh::win32::wait_tick();                                      // does not hang without a timer
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
}
