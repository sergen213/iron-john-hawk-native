// Sounds: a list of those in memory, and 16 channels that play them.
#include "core/log.h"
#include "port/media.h"
#include "port/media_calls.h"
#include "port/media_trial.h"
#include <algorithm>
#include <cstring>
#include <format>
#include <strings.h>

namespace ijh::port::medium {
using namespace guest;
using platform::Playing;
using platform::Voice;
namespace {
constexpr int16_t kNoChannel = -1;
constexpr uint8_t kNewVolume = 100;
constexpr int kFullVolume = 127, kSteps = 10; // the player's settings go up to 10
constexpr int kSpeechRate = 22050;

platform::Device& device() { return ref<platform::Device>(0x50e8a4); }
uint32_t& sound_on() { return ref<uint32_t>(0x446ef8); }
uint32_t& started() { return ref<uint32_t>(0x446ef4); }
uint32_t& without_sound() { return ref<uint32_t>(0x45a254); }   // music asks for it too
int32_t& volume_in_use() { return ref<int32_t>(0x446f00); }

// Unused entries form a list too.
Ptr<SoundEntry>& first_free() { return ref<Ptr<SoundEntry>>(0x50e810); }
Ptr<SoundEntry>& entries() { return ref<Ptr<SoundEntry>>(0x50e814); } // all of them, in one block
Ptr<SoundEntry>& first_used() { return ref<Ptr<SoundEntry>>(0x50e818); }
uint32_t& room() { return ref<uint32_t>(0x50e81c); }
SoundEntry& entry(uint16_t n) { return entries().get()[n]; }
uint16_t number_of(const SoundEntry& e) { return uint16_t(&e - entries().get()); }

void remark(std::string_view text) { log::debug(log::Cat::Audio, "{}", text); }
} // namespace

// ---- start and end -----------------------------------------------------------------------------------------------------------
void start_sound() {
    constexpr addr kOptions = 0x44c700, kNoSound = 0x44c6f8, kSettingsFile = 0x4447b8; // texts
    sound_on() = platform::read_setting(kOptions, kNoSound, 0, kSettingsFile) == 0 && platform::open_sound(device());
    for (int n = 0; n < kChannels; ++n) channel(n) = {};
    if (has_sound()) platform::set_master_volume(device(), kFullVolume);
    else without_sound() = 1;
    started() = 1;
}
void end_sound() {
    if (!started()) return;
    started() = 0;
    platform::close_sound();
}
void report_sound() {
    if (!has_sound()) { remark("there is no sound"); return; }
    std::string text = std::format("sound: {}; channels:", platform::sound_error());
    for (int n = 0; n < kChannels; ++n) text += channel(n).voice ? std::format(" {}", uint32_t(platform::state(channel(n).voice))) : " -";
    remark(text);
}
void set_effects_volume(int v) {
    if (!has_sound() || v == volume_in_use()) return;
    volume_in_use() = v;
    platform::set_master_volume(device(), v * kFullVolume / kSteps);
}

// ---- the list ----------------------------------------------------------------------------------------------------------------
bool start_sound_list(uint32_t count) {
    if (!has_sound()) return false;
    room() = count;
    entries().value = take_memory(count * uint32_t(sizeof(SoundEntry)));
    if (!entries()) return false;
    first_used() = {};
    first_free() = {};
    for (uint32_t n = 0; n < count; ++n) {
        SoundEntry& e = entries().get()[n];
        e.next = first_free();
        first_free().value = to_guest(&e);
    }
    return true;
}
void end_sound_list() { if (has_sound()) give_back(entries().value); }

bool read_sound(addr name, Sound& s) {
    if (!has_sound()) return false;
    s.data = platform::read_wave(name);
    if (!s.data) { give_up(std::format("Sound file load failed: {}, {}", ptr<const char>(name), platform::sound_error())); return false; }
    s.volume = kNewVolume; s.channel = kNoChannel; s.loaded = 1; s.is_speech = 0;
    return true;
}
namespace {
// The original was to unpack speech here, but the function for it does nothing: what is heard is silence, and of length 0. The game has no speech files.
void unpack(Sound& s) {
    constexpr uint32_t kFactor = 4;
    const addr packed = s.data;
    s.data = platform::take_wave_memory(s.bytes * kFactor);
    s.bytes = ref<uint32_t>(0x468a30);                       // never set
    platform::give_back_wave_memory(packed);
    s.loaded = 0;
}
bool read_speech(addr name, Sound& s) {
    s.bytes = platform::file_bytes(name);
    const addr data = platform::take_wave_memory(s.bytes), mode = 0x44c61c; // rb
    if (const addr file = call(0x418750, {.eax = name, .edx = mode})) {
        call(0x418c78, {.eax = data, .ecx = file, .edx = 1, .ebx = s.bytes});
        call(0x418b8c, {.eax = file});
    }
    s.data = data;
    if (!data) { give_up(std::format("Sound file load failed: {}, {}", ptr<const char>(name), platform::sound_error())); return false; }
    s.is_speech = 1; s.volume = kNewVolume; s.channel = kNoChannel;
    unpack(s);
    return true;
}
template <bool (*Read)(addr, Sound&)> bool add(addr name, uint16_t& number) {
    if (!has_sound()) return false;
    for (SoundEntry* e = first_used().get(); e; e = e->next.get())
        if (strcasecmp(ptr<const char>(e->name), ptr<const char>(name)) == 0) { ++e->users; number = number_of(*e); return true; }
    if (!first_free()) return false;
    addr sound = take_memory(sizeof(Sound));
    if (!sound) return false;
    addr copy = take_memory(uint32_t(std::strlen(ptr<const char>(name))) + 1);
    if (!copy || !Read(name, ref<Sound>(sound))) {
        if (copy) give_back(copy);
        give_back(sound);
        return false;
    }
    std::strcpy(ptr<char>(copy), ptr<const char>(name));
    SoundEntry& e = *first_free();
    first_free() = e.next;
    e = {first_used(), copy, 1, {sound}};
    first_used().value = to_guest(&e);
    number = number_of(e);
    return true;
}
} // namespace
bool add_sound(addr name, uint16_t& number) { return add<read_sound>(name, number); }
bool add_speech(addr name, uint16_t& number) { return add<read_speech>(name, number); }
void drop_sound(uint16_t number) {
    if (!has_sound()) return;
    SoundEntry& e = entry(number);
    if (--e.users) return;
    give_back(e.name);
    release_sound(*e.sound);
    give_back(e.sound.value);
    Ptr<SoundEntry>* link = &first_used();
    while (link->get() != &e) link = &(*link)->next;
    *link = e.next;
    e.next = first_free();
    first_free().value = to_guest(&e);
}
Sound* sound(uint16_t number) { return has_sound() ? entry(number).sound.get() : nullptr; }
void release_sound(Sound& s) {
    if (!has_sound()) return;
    stop(s);
    platform::give_back_wave_memory(s.data);
    if (s.channel != kNoChannel) channel(s.channel).sound = {};
    s.loaded = 0;
}

// ---- playing -----------------------------------------------------------------------------------------------------------------
namespace {
// The sound goes on in its old channel, but nobody can reach it there any more.
void leave_channel(Sound& s) {
    if (s.channel == kNoChannel) return;
    channel(s.channel).sound = {};
    s.channel = kNoChannel;
}
// The first channel that is free or whose sound has ended.
int find_channel(bool also_left_ones) {
    for (int n = 0; n < kChannels; ++n) {
        Channel& c = channel(n);
        if (!c.voice) return n;
        const bool done = platform::state(c.voice) == Playing::Done;
        if (!done && !(also_left_ones && !c.sound)) continue;
        if (c.sound) { c.sound->channel = kNoChannel; c.sound = {}; }
        platform::free_voice(c.voice);
        c.voice = 0;
        return n;
    }
    return kChannels;
}
Voice take_channel(Sound& s, int n) {
    channel(n).voice = platform::new_voice(device());
    channel(n).sound.value = to_guest(&s);
    s.channel = int16_t(n);
    if (!channel(n).voice) give_up(std::format("SND: no voice: {}", platform::sound_error()));
    set_effects_volume(effects_volume());
    platform::set_volume(channel(n).voice, s.volume);
    return channel(n).voice;
}
void use_wave(Voice v, const Sound& s) { if (!platform::set_wave(v, s.data)) give_up(std::format("SND: not a wave: {}", platform::sound_error())); }
} // namespace
void play(Sound& s) {
    if (!has_sound()) return;
    leave_channel(s);
    const int n = find_channel(true);
    if (n == kChannels) { remark("no channel is free for a sound"); return; }
    const Voice v = take_channel(s, n);
    if (s.is_speech) platform::set_samples(v, s.data, s.bytes, kSpeechRate);
    else use_wave(v, s);
    platform::start(v);
}
// Speech cannot be repeated. Unlike play, this does not end sounds that nobody can reach.
void repeat(Sound& s, int times) {
    if (!has_sound()) return;
    leave_channel(s);
    const int n = find_channel(false);
    if (n == kChannels) return;
    const Voice v = take_channel(s, n);
    use_wave(v, s);
    platform::set_repeats(v, times);
    platform::start(v);
}
int repeats_left(const Sound& s) { return has_sound() && s.channel != kNoChannel ? platform::repeats_left(channel(s.channel).voice) : 0; }
Playing state(const Sound& s) { return has_sound() && s.channel != kNoChannel ? platform::state(channel(s.channel).voice) : Playing::Done; }
void stop(Sound& s) { if (state(s) != Playing::Done) platform::stop(channel(s.channel).voice); }
void set_volume(Sound& s, uint8_t v) {
    if (!has_sound()) return;
    s.volume = v;
    if (state(s) == Playing::Done) return;
    set_effects_volume(effects_volume());
    platform::set_volume(channel(s.channel).voice, v);
}
uint8_t volume(const Sound& s) { return has_sound() ? s.volume : 0; }
void pause_sounds() {
    if (!has_sound()) return;
    for (int n = 0; n < kChannels; ++n) if (const Voice v = channel(n).voice; v && platform::state(v) == Playing::Yes) platform::pause(v);
}
void resume_sounds() {
    if (!has_sound()) return;
    for (int n = 0; n < kChannels; ++n) if (const Voice v = channel(n).voice; v && platform::state(v) == Playing::Paused) platform::resume(v);
}

// ---- the list of functions, with invented situations --------------------------------------------------------------------------
namespace {
using Random = std::mt19937;
using Outputs = std::vector<Function::Output>;
uint32_t below(Random& r, uint32_t n) { return r() % n; }
// Everything of this subsystem on the heap, and what eax and edx point to.
void heap(const Call&, Outputs& out) {
    if (entries()) {
        out.push_back({entries().value, room() * uint32_t(sizeof(SoundEntry))});
        for (const SoundEntry* e = first_used().get(); e; e = e->next.get()) if (e->sound) { out.push_back({e->sound.value, sizeof(Sound)}); }
    }
    for (int n = 0; n < kChannels; ++n) if (channel(n).sound) out.push_back({channel(n).sound.value, sizeof(Sound)});
}
void heap_and_sound(const Call& c, Outputs& out) { heap(c, out); out.push_back({c.r.eax, sizeof(Sound)}); }
void heap_and_number(const Call& c, Outputs& out) { heap(c, out); out.push_back({c.r.edx, 2}); }

constexpr uint32_t kEntries = 6;
const char* const kNames[] = {"SOUND\\STEP.WAV", "sound\\step.wav", "SOUND\\GUN.WAV", "SOUND\\DOOR.WAV", "", "SOUND\\GUN.WAVE", "SOUND\\SEA.WAV"};
addr text(const char* s) { const addr a = trial::memory(uint32_t(std::strlen(s)) + 1); std::strcpy(ptr<char>(a), s); return a; }
addr some_sound(Random& r) {
    const addr a = trial::memory(sizeof(Sound));
    ref<Sound>(a) = {1, 0x1000 + below(r, 100) * 16, kNoChannel, uint8_t(r()), below(r, 4) == 0, below(r, 1000)};
    return a;
}
// A list with some sounds, and channels in all states.
void situation(Random& r, Call& c) {
    sound_on() = below(r, 12) != 0;
    ref<int32_t>(0x45a03c) = int(below(r, 11));
    volume_in_use() = int(below(r, 12)) - 1;
    device() = 7;
    room() = kEntries;
    entries().value = trial::memory(kEntries * sizeof(SoundEntry));
    first_used() = first_free() = {};
    std::vector<addr> sounds;
    for (uint32_t n = 0; n < kEntries; ++n) {
        SoundEntry& e = entries().get()[n];
        Ptr<SoundEntry>& list = below(r, 5) == 0 && n > 0 ? first_free() : first_used();
        if (&list == &first_used()) {
            e.name = text(kNames[below(r, std::size(kNames))]); e.users = 1 + below(r, 3); e.sound.value = some_sound(r);
            sounds.push_back(e.sound.value);
        }
        e.next = list;
        list.value = to_guest(&e);
    }
    const uint32_t full = below(r, 3);
    for (int n = 0; n < kChannels; ++n) {
        Channel& k = channel(n);
        k = {full == 0 || below(r, 6) ? 0x100u + uint32_t(n) : 0, {}};
        if (!k.voice || below(r, 4) == 0) continue;
        const addr s = sounds[below(r, uint32_t(sounds.size()))];
        if (ref<Sound>(s).channel != kNoChannel) continue;
        k.sound.value = s;
        ref<Sound>(s).channel = int16_t(n);
    }
    c.r.eax = sounds[below(r, uint32_t(sounds.size()))];
    c.r.edx = r();
}
void adding(Random& r, Call& c) { situation(r, c); c.r.eax = text(kNames[below(r, std::size(kNames))]); c.r.edx = trial::memory(4); }
void by_number(Random& r, Call& c) {
    situation(r, c);
    const SoundEntry* e = first_used().get();
    for (uint32_t skip = below(r, kEntries); skip && e->next; --skip) e = e->next.get();
    c.r.eax = number_of(*e) | r() << 16;
}
constexpr auto kProve = &trial::prove;
constexpr Function kFunctions[] = {
    {.where = 0x4265f0, .name = "start the list of sounds", .run = [](Call& c) { c.r.eax = start_sound_list(c.r.eax); }, .prologue = 9,
     .vary_call = [](Random& r, Call& c) { situation(r, c); c.r.eax = below(r, 20); }, .variations = 300, .prove = kProve},
    {.where = 0x426678, .name = "end the list of sounds", .run = [](Call&) { end_sound_list(); }, .prologue = 7, .result = 0, .vary_call = situation, .variations = 100, .prove = kProve},
    // Goes with them: 0x40a384 0x40a38c 0x40a390 0x426cac 0x426d08
    {.where = 0x42668c, .name = "add a sound", .run = [](Call& c) { c.r.eax = add_sound(c.r.eax, ref<uint16_t>(c.r.edx)); }, .prologue = 5, .outputs = heap_and_number, .vary_call = adding, .variations = 1500, .prove = kProve},
    {.where = 0x4267b0, .name = "add speech", .run = [](Call& c) { c.r.eax = add_speech(c.r.eax, ref<uint16_t>(c.r.edx)); }, .prologue = 5, .outputs = heap_and_number, .vary_call = adding, .variations = 1500, .prove = kProve},
    {.where = 0x4268d4, .name = "drop a sound", .run = [](Call& c) { drop_sound(uint16_t(c.r.eax)); }, .prologue = 5, .result = 0, .outputs = heap, .vary_call = by_number, .variations = 1500, .prove = kProve},
    {.where = 0x426970, .name = "a sound of the list", .run = [](Call& c) { c.r.eax = to_guest(sound(uint16_t(c.r.eax))); }, .prologue = 7, .vary_call = by_number, .variations = 100, .prove = kProve},
    {.where = 0x426994, .name = "name of a sound", .run = [](Call& c) { c.r.eax = has_sound() ? entry(uint16_t(c.r.eax)).name : 0; }, .prologue = 7, .vary_call = by_number, .variations = 100, .prove = kProve},
    // Goes with them: 0x427578
    {.where = 0x4269c0, .name = "start the sound", .run = [](Call&) { start_sound(); }, .prologue = 6, .result = 0, .vary_call = situation, .variations = 50, .prove = kProve},
    {.where = 0x426ad0, .name = "report on the sound", .run = [](Call&) { report_sound(); }, .prologue = 5, .result = 0, .vary_call = situation, .variations = 200, .prove = kProve},
    {.where = 0x426b9c, .name = "end the sound", .run = [](Call&) { end_sound(); }, .prologue = 7, .result = 0, .vary_call = [](Random& r, Call& c) { situation(r, c); started() = below(r, 2); }, .variations = 50, .prove = kProve},
    // Goes with them: 0x426bfc
    {.where = 0x426bbc, .name = "volume of all sounds", .run = [](Call& c) { set_effects_volume(int(c.r.eax)); }, .prologue = 7, .result = 0,
     .vary_call = [](Random& r, Call& c) { situation(r, c); c.r.eax = below(r, 11); }, .variations = 200, .prove = kProve},
    {.where = 0x426c3c, .name = "read a sound", .run = [](Call& c) { c.r.eax = read_sound(c.r.eax, ref<Sound>(c.r.edx)); }, .prologue = 5,
     .outputs = [](const Call& c, Outputs& out) { out.push_back({c.r.edx, sizeof(Sound)}); },
     .vary_call = [](Random& r, Call& c) { situation(r, c); c.r.eax = text(kNames[0]); c.r.edx = some_sound(r); }, .variations = 200, .prove = kProve},
    {.where = 0x426dbc, .name = "release a sound", .run = [](Call& c) { release_sound(ref<Sound>(c.r.eax)); }, .prologue = 10, .result = 0, .outputs = heap_and_sound, .vary_call = situation, .variations = 500, .prove = kProve},
    {.where = 0x426dfc, .name = "play a sound", .run = [](Call& c) { play(ref<Sound>(c.r.eax)); }, .prologue = 5, .result = 0, .outputs = heap_and_sound, .vary_call = situation, .variations = 2000, .prove = kProve},
    {.where = 0x4271c8, .name = "repeat a sound", .run = [](Call& c) { repeat(ref<Sound>(c.r.eax), int(c.r.edx)); }, .prologue = 5, .result = 0, .outputs = heap_and_sound, .vary_call = situation, .variations = 2000, .prove = kProve},
    {.where = 0x427350, .name = "repeats left", .run = [](Call& c) { c.r.eax = uint32_t(repeats_left(ref<Sound>(c.r.eax))); }, .prologue = 7, .vary_call = situation, .variations = 200, .prove = kProve},
    {.where = 0x42737c, .name = "stop a sound", .run = [](Call& c) { stop(ref<Sound>(c.r.eax)); }, .prologue = 5, .result = 0, .outputs = heap_and_sound, .vary_call = situation, .variations = 300, .prove = kProve},
    {.where = 0x4273c8, .name = "state of a sound", .run = [](Call& c) { c.r.eax = uint32_t(state(ref<Sound>(c.r.eax))); }, .prologue = 7, .vary_call = situation, .variations = 200, .prove = kProve},
    {.where = 0x4273f8, .name = "set the volume of a sound", .run = [](Call& c) { set_volume(ref<Sound>(c.r.eax), uint8_t(c.r.edx)); }, .prologue = 5, .result = 0, .outputs = heap_and_sound, .vary_call = situation, .variations = 500, .prove = kProve},
    {.where = 0x427464, .name = "volume of a sound", .run = [](Call& c) { c.r.eax = volume(ref<Sound>(c.r.eax)); }, .prologue = 7, .result = 0xff, .vary_call = situation, .variations = 100, .prove = kProve},
    {.where = 0x427474, .name = "pause the sounds", .run = [](Call&) { pause_sounds(); }, .prologue = 5, .result = 0, .vary_call = situation, .variations = 300, .prove = kProve},
    {.where = 0x4274cc, .name = "resume the sounds", .run = [](Call&) { resume_sounds(); }, .prologue = 5, .result = 0, .vary_call = situation, .variations = 300, .prove = kProve},
};
} // namespace
std::span<const Function> sound_functions() { return kFunctions; }
} // namespace ijh::port::medium
