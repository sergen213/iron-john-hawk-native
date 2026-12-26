// The nine Smacker functions of the film player at 0x427bc4. The game paints 8-bit pictures into the run format of its
// own sprite routine, so a picture must be written with the caller's pitch and nothing between the rows may change.
#include "reference/win32/internal.h"
#include <algorithm>

namespace ijh::win32 {
namespace {
struct Smack { // the documented head of RAD's structure
    uint32_t version, width, height, frames, ms_per_frame, type, largest[7], sizes[5], track_type[7], extra, new_palette;
    uint8_t palette[772];
    uint32_t palette_type, frame, frame_size, sound_size;
};
static_assert(offsetof(Smack, new_palette) == 0x68 && offsetof(Smack, palette) == 0x6c && offsetof(Smack, palette_type) == 0x370);
struct { addr buffer = 0; uint32_t left = 0, top = 0, pitch = 0, lines = 0; } g_target; // the game shows one film at a time

uint32_t SmackSoundUseMSS(uint32_t) { return 1; }
uint32_t SmackSoundCheck() { return 1; }
uint32_t SmackOpen(const char* name, uint32_t, uint32_t) {
    const auto film = host::open_film(name);
    if (!film) return 0;
    const addr a = alloc(sizeof(Smack));
    auto& s = ref<Smack>(a);
    s.version = 0x324b4d53; s.width = film->width; s.height = film->height; s.frames = film->pictures; s.ms_per_frame = film->picture_ms;
    std::ranges::copy(host::film_palette(), s.palette);
    s.new_palette = 1;
    g_target = {};
    return a;
}
void SmackVolumePan(uint32_t, uint32_t, uint32_t volume, uint32_t) { host::set_film_level(volume); }
void SmackToBuffer(Smack*, uint32_t left, uint32_t top, uint32_t pitch, uint32_t height, addr buffer, uint32_t) { g_target = {buffer, left, top, pitch, height}; }
uint32_t SmackDoFrame(const Smack* s) {
    if (!host::film_playing()) return 0;
    const auto& t = g_target;
    const uint32_t shown = t.left < t.pitch ? std::min(s->width, t.pitch - t.left) : 0;
    for (uint32_t y = 0; y < s->height && y + t.top < t.lines; ++y) std::memcpy(ptr<uint8_t>(t.buffer) + (y + t.top) * t.pitch + t.left, host::film_pixels().data() + size_t(y) * s->width, shown);
    host::begin_film();
    return 0;
}
void SmackNextFrame(Smack* s) {
    if (!host::film_playing()) return;
    s->frame = host::next_film_picture();
    s->new_palette = host::film_palette_changed();
    if (s->new_palette) std::ranges::copy(host::film_palette(), s->palette);
}
uint32_t SmackWait(const Smack* s) { return host::film_waits(s->frame); }
void SmackClose(addr s) { host::close_film(); guest::free(s); }
} // namespace

void register_smack() {
#define SMK(fn, bytes) export_symbol("smackw32", "_" #fn "@" #bytes, stdcall_thunk<fn>(#fn))
    SMK(SmackOpen, 12); SMK(SmackClose, 4); SMK(SmackDoFrame, 4); SMK(SmackNextFrame, 4); SMK(SmackSoundCheck, 0); SMK(SmackSoundUseMSS, 4); SMK(SmackToBuffer, 28);
    SMK(SmackVolumePan, 16); SMK(SmackWait, 4);
#undef SMK
}
} // namespace ijh::win32
