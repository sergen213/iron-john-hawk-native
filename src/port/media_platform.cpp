// media_platform.h on top of the libraries that the original program uses, as src/win32 emulates them. Only the keys come directly from there.
#include "port/media_platform.h"
#include "port/media_calls.h"
#include "port/media_trial.h"
#include "port/script_engine.h"
#include "win32/host.h"
#include <cstring>

namespace ijh::port::platform {
using namespace guest;
using engine::Scratch;
using engine::Shared;
using medium::imported;
namespace {
// Places in the program's import table.
enum Import : addr {
    SmackClose = 0x43f3dc, SmackDoFrame = 0x43f3e0, SmackNextFrame = 0x43f3e4, SmackOpen = 0x43f3e8, SmackToBuffer = 0x43f3f4, SmackVolumePan = 0x43f3f8, SmackWait = 0x43f3fc,
    AllocateSample = 0x43f404, EndSample = 0x43f408, FileRead = 0x43f40c, FileSize = 0x43f410, InitSample = 0x43f41c, LastError = 0x43f420, MemAlloc = 0x43f428, MemFree = 0x43f42c,
    RedbookClose = 0x43f430, RedbookOpen = 0x43f434, RedbookPlay = 0x43f438, RedbookVolume = 0x43f43c, RedbookStatus = 0x43f440, RedbookStop = 0x43f444, RedbookTrackInfo = 0x43f448, RedbookTracks = 0x43f44c,
    RegisterTimer = 0x43f450, ReleaseSample = 0x43f454, ReleaseTimer = 0x43f458, ResumeSample = 0x43f45c, SampleLoopCount = 0x43f460, SampleStatus = 0x43f464, MasterVolume = 0x43f468,
    SampleAddress = 0x43f470, SampleFile = 0x43f474, SetSampleLoopCount = 0x43f478, SamplePlaybackRate = 0x43f47c, SampleType = 0x43f480, SampleVolume = 0x43f484, TimerFrequency = 0x43f488,
    SoundShutdown = 0x43f48c, StartSample = 0x43f490, StartTimer = 0x43f494, SoundStartup = 0x43f498, StopSample = 0x43f49c, WaveOutOpen = 0x43f4a4,
    DispatchMessage = 0x43f388, GetKeyState = 0x43f390, PeekMessage = 0x43f3ac, TranslateMessage = 0x43f3d0, CloseHandle = 0x43f4ac, CreateMutex = 0x43f4c0, GetLastError = 0x43f53c,
    ProfileInt = 0x43f558, ReleaseMutex = 0x43f5a4, WriteProfileString = 0x43f624,
};
struct WaveFormat { uint16_t kind, channels; uint32_t rate, bytes_per_second; uint16_t block, bits, extra; };
struct FilmHead { uint32_t version, width, height, pictures, unknown_10[22], new_palette; uint8_t palette[768]; };
} // namespace

// ---- sounds ---------------------------------------------------------------------------------------------------------------
bool open_sound(Device& device) {
    imported(SoundStartup);
    const Shared<WaveFormat> format({1, 1, 22050, 22050, 1, 8, 0});
    const Shared<Device> opened;
    const bool good = imported(WaveOutOpen, {opened.at(), 0, ~0u, format.at()}) == 0;
    device = *opened;
    return good;
}
void close_sound() { imported(SoundShutdown); }
std::string sound_error() { return ptr<const char>(imported(LastError)); }
void set_master_volume(Device d, int v) { imported(MasterVolume, {d, uint32_t(v)}); }

Voice new_voice(Device d) {
    const Voice v = imported(AllocateSample, {d});
    if (v) imported(InitSample, {v});
    return v;
}
void free_voice(Voice v) { imported(ReleaseSample, {v}); }
bool set_wave(Voice v, addr file) { return imported(SampleFile, {v, file, ~0u}); }
void set_samples(Voice v, addr data, uint32_t bytes, int rate) {
    imported(SamplePlaybackRate, {v, uint32_t(rate)});
    imported(SampleType, {v, 0, 0});
    imported(SampleAddress, {v, data, bytes});
}
void set_volume(Voice v, int volume) { imported(SampleVolume, {v, uint32_t(volume)}); }
void set_repeats(Voice v, int times) { imported(SetSampleLoopCount, {v, uint32_t(times)}); }
int repeats_left(Voice v) { return int(imported(SampleLoopCount, {v})); }
void start(Voice v) { imported(StartSample, {v}); }
void pause(Voice v) { imported(StopSample, {v}); }
void resume(Voice v) { imported(ResumeSample, {v}); }
void stop(Voice v) { imported(EndSample, {v}); }
Playing state(Voice v) { return Playing(imported(SampleStatus, {v})); }

addr read_wave(addr path) { return imported(FileRead, {path, 0}); }
addr take_wave_memory(uint32_t bytes) { return imported(MemAlloc, {bytes}); }
void give_back_wave_memory(addr memory) { imported(MemFree, {memory}); }
uint32_t file_bytes(addr path) { return imported(FileSize, {path}); }

// ---- music ----------------------------------------------------------------------------------------------------------------
Disc open_music() { return imported(RedbookOpen, {0}); }
void close_music(Disc d) { imported(RedbookClose, {d}); }
Music music_state(Disc d) { return Music(imported(RedbookStatus, {d})); }
int music_tracks(Disc d) { return int(imported(RedbookTracks, {d})); }
void play_track(Disc d, int track) {
    const Shared<uint32_t> from, to;
    imported(RedbookTrackInfo, {d, uint32_t(track), from.at(), to.at()});
    imported(RedbookPlay, {d, *from, *to});
}
void stop_music(Disc d) { imported(RedbookStop, {d}); }
void set_music_volume(Disc d, int v) { imported(RedbookVolume, {d, uint32_t(v)}); }

// ---- films ----------------------------------------------------------------------------------------------------------------
Film open_film(addr path, bool with_sound) { return imported(SmackOpen, {path, 0xfe400u | (with_sound ? 0x60 : 0), ~0u}); }
void close_film(Film f) { imported(SmackClose, {f}); }
FilmSize film_size(Film f) { const auto& h = ref<const FilmHead>(f); return {h.width, h.height, h.pictures}; }
void set_film_volume(Film f, int v) { imported(SmackVolumePan, {f, 0xfe000, uint32_t(v), 0x8000}); }
void set_film_target(Film f, addr pixels, uint32_t left, uint32_t pitch, uint32_t lines) { imported(SmackToBuffer, {f, left, 0, pitch, lines, pixels, 0}); }
bool draw_film(Film f) { return imported(SmackDoFrame, {f}) == 0; }
void next_picture(Film f) { imported(SmackNextFrame, {f}); }
bool film_waits(Film f) { return imported(SmackWait, {f}); }
bool has_new_palette(Film f) { return ref<const FilmHead>(f).new_palette; }
std::span<const uint8_t, 768> film_palette(Film f) { return ref<const FilmHead>(f).palette; }

// ---- keys ----------------------------------------------------------------------------------------------------------------
void open_keyboard() { if (!trial::on_paper()) win32::keep_keys(true); }
void close_keyboard() { if (!trial::on_paper()) win32::keep_keys(false); }
std::vector<Key> take_keys() {
    std::vector<Key> keys;
    for (const win32::KeyChange& k : win32::take_keys()) keys.push_back({k.dik, k.down});
    return keys;
}
std::array<uint8_t, 256> held_keys() {
    return trial::on_paper() ? trial::held_keys() : win32::held_keys();
}
bool is_locked(Lock l) { return imported(GetKeyState, {uint32_t(l)}) & 1; }

// ---- time, windows, settings -----------------------------------------------------------------------------------------------
namespace {
void (*g_tick)() = nullptr;
uint32_t g_timer = 0;
} // namespace
void start_clock(int per_second, void (*tick)()) {
    g_tick = tick;
    static const addr entry = make_thunk("clock", [](Call& c) { g_tick(); c.r.eax = 0; }, 4);
    g_timer = imported(RegisterTimer, {entry});
    imported(TimerFrequency, {g_timer, uint32_t(per_second)});
    imported(StartTimer, {g_timer});
}
void stop_clock() { imported(ReleaseTimer, {g_timer}); }

void handle_window_message() {
    const Scratch message(28);
    if (!imported(PeekMessage, {message.at(), 0, 0, 0, 1})) return;
    imported(TranslateMessage, {message.at()});
    imported(DispatchMessage, {message.at()});
}
uint32_t claim_single_run(const char* name) {
    constexpr uint32_t kExists = 183;
    const Scratch text(uint32_t(std::strlen(name)) + 1);
    std::strcpy(ptr<char>(text.at()), name);
    const uint32_t claim = imported(CreateMutex, {0, 1, text.at()});
    if (claim && imported(GetLastError) == kExists) { imported(CloseHandle, {claim}); return 0; }
    return claim;
}
void end_single_run(uint32_t claim) { imported(ReleaseMutex, {claim}); imported(CloseHandle, {claim}); }
int read_setting(addr section, addr key, int fallback, addr file) { return int(imported(ProfileInt, {section, key, uint32_t(fallback), file})); }
void write_setting(addr section, addr key, const char* value, addr file) {
    const Scratch text(uint32_t(std::strlen(value)) + 1);
    std::strcpy(ptr<char>(text.at()), value);
    imported(WriteProfileString, {section, key, text.at(), file});
}
} // namespace ijh::port::platform
