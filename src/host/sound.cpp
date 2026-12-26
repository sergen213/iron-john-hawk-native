// Voices of the mixer, by number.
#include "audio/mixer.h"
#include "host/internal.h"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <map>
#include <utility>

namespace ijh::host {
namespace {
struct Slot { audio::Voice voice; bool paused = false; };
audio::Mixer g_mixer;
bool g_open = false;
std::mutex g_slots_mutex;                                     // the set; the voices belong to the mixer's lock
std::map<Voice, std::unique_ptr<Slot>> g_slots;
Voice g_next = 0x00a50001;

Slot* slot(Voice h) { std::lock_guard l(g_slots_mutex); const auto it = g_slots.find(h); return it == g_slots.end() ? nullptr : it->second.get(); }
template <class F> void with(Voice h, F f) { if (Slot* const s = slot(h)) { const auto l = g_mixer.lock(); f(*s); } }
float level(int v) { return float(std::clamp(v, 0, 127)) / 127; }
struct Voices { std::vector<std::pair<Voice, Slot>> slots; Voice next; };
} // namespace

audio::Mixer& mixer() { return g_mixer; }
bool open_sound(std::string& error) {
    if (g_open) return true;
    const Options& o = options();
    g_mixer.set_volumes({o.master_volume, o.music_volume, o.effects_volume, o.voice_volume});
    return g_open = g_mixer.open(o.audio_device, error);
}
void shutdown() { if (std::exchange(g_open, false)) g_mixer.close(); }
void set_volumes(int master, int music, int effects, int voice) { g_mixer.set_volumes({master, music, effects, voice}); }
void set_audio_paused(bool p) { g_mixer.set_paused(p); }
void set_effects_level(int v) { for (const auto g : {audio::Group::Effects, audio::Group::Voice}) g_mixer.set_guest_volume(g, level(v)); }

Voice new_voice() {
    auto s = std::make_unique<Slot>();
    g_mixer.add(&s->voice);
    std::lock_guard l(g_slots_mutex);
    const Voice h = g_next++;
    g_slots[h] = std::move(s);
    return h;
}
void free_voice(Voice h) {
    std::unique_ptr<Slot> s;
    { std::lock_guard l(g_slots_mutex); const auto it = g_slots.find(h); if (it == g_slots.end()) return; s = std::move(it->second); g_slots.erase(it); }
    g_mixer.remove(&s->voice);
}
void reset_voice(Voice h) { with(h, [](Slot& s) { s.voice = {}; s.voice.rate = 11025; s.voice.format = {11025, 1, 8}; s.paused = false; }); }
bool set_wave(Voice h, std::span<const uint8_t> file) {
    Slot* const s = slot(h);
    if (!s || file.size() < 12 || std::memcmp(&file[0], "RIFF", 4) != 0 || std::memcmp(&file[8], "WAVE", 4) != 0) return false;
    const auto word = [&](size_t at) { uint32_t v; std::memcpy(&v, &file[at], 4); return v; };
    const uint64_t end = std::min<uint64_t>(file.size(), uint64_t(word(4)) + 8);
    audio::Voice v;
    v.group = audio::Group::Effects;
    bool format = false;
    for (uint64_t at = 12; at + 8 <= end;) {
        const uint32_t n = word(at + 4);
        if (std::memcmp(&file[at], "fmt ", 4) == 0 && n >= 16 && at + 24 <= end) {
            const uint32_t kind = word(at + 8), rate = word(at + 12), bits = word(at + 20) >> 16;
            format = (kind & 0xffff) == 1 && (bits == 8 || bits == 16) && rate && ((kind >> 16) == 1 || (kind >> 16) == 2);
            v.format = {int(rate), int(kind >> 16), int(bits)};
            v.rate = int(rate);
        } else if (std::memcmp(&file[at], "data", 4) == 0) { v.data = file.data() + at + 8; v.bytes = uint32_t(std::min<uint64_t>(n, end - at - 8)); break; }
        at += 8 + uint64_t(n) + (n & 1);
    }
    if (!format || !v.data) return false;
    const auto l = g_mixer.lock();
    v.gain = s->voice.gain;
    s->voice = v;
    return true;
}
void set_samples(Voice h, std::span<const uint8_t> d) { with(h, [&](Slot& s) { s.voice.data = d.data(); s.voice.bytes = uint32_t(d.size()); s.voice.group = audio::Group::Voice; }); } // only speech is played this way
void set_sample_format(Voice h, int channels, int bits) { with(h, [&](Slot& s) { s.voice.format.channels = channels; s.voice.format.bits = bits; }); }
void set_sample_rate(Voice h, int rate) { with(h, [&](Slot& s) { s.voice.rate = rate; }); }
void set_volume(Voice h, int v) { with(h, [&](Slot& s) { s.voice.gain = level(v); }); }
void set_repeats(Voice h, int times) { with(h, [&](Slot& s) { s.voice.plays = times; }); }
int repeats_left(Voice h) { int n = 0; with(h, [&](Slot& s) { n = s.voice.plays; }); return n; }
void start(Voice h) { with(h, [](Slot& s) { s.voice.position = 0; s.voice.playing = true; s.paused = false; }); }
void pause(Voice h) { with(h, [](Slot& s) { if (std::exchange(s.voice.playing, false)) s.paused = true; }); }
void resume(Voice h) { with(h, [](Slot& s) { if (std::exchange(s.paused, false)) s.voice.playing = true; }); }
void stop(Voice h) { with(h, [](Slot& s) { s.voice.playing = false; s.paused = false; }); }
Playing state(Voice h) { Playing p = Playing::Free; with(h, [&](Slot& s) { p = s.voice.playing ? Playing::Yes : s.paused ? Playing::Paused : Playing::Done; }); return p; }
void stop_voices_in(const uint8_t* from, const uint8_t* to) {
    const std::lock_guard l(g_slots_mutex);
    const auto k = g_mixer.lock();
    for (auto& [_, s] : g_slots) if (s->voice.data >= from && s->voice.data < to) { s->voice.playing = false; s->paused = false; }
}

std::shared_ptr<const void> voices() {
    auto v = std::make_shared<Voices>();
    std::lock_guard l(g_slots_mutex);
    const auto k = g_mixer.lock();
    for (const auto& [h, s] : g_slots) v->slots.emplace_back(h, *s);
    v->next = g_next;
    return v;
}
void set_voices(const std::shared_ptr<const void>& to) {
    const auto& v = *static_cast<const Voices*>(to.get());
    std::lock_guard l(g_slots_mutex);
    for (const auto& [_, s] : g_slots) g_mixer.remove(&s->voice);
    g_slots.clear();
    for (const auto& [h, s] : v.slots) g_mixer.add(&(g_slots[h] = std::make_unique<Slot>(s))->voice);
    g_next = v.next;
}
} // namespace ijh::host
