// Today's way to the rest of the program: parts that other files rewrite are called at the original's addresses, where src/game may have put something in
// front of them and where a comparison finds them.
#include "port/levels_platform.h"
#include <cstring>
#include <utility>
#include "port/drawing.h"
#include "port/levels_moments.h"
#include "port/script_rehearsal.h"

namespace ijh::port::level {
namespace {
thread_local Moment t_moment = Moment::None;
}
During::During(Moment m) { t_moment = m; }
During::~During() { t_moment = Moment::None; }
Moment moment(addr return_address) {
    if (t_moment != Moment::None) return t_moment;
    switch (return_address) {
    case 0x42b12d: return Moment::StepBegins;
    case 0x42b15b: return Moment::ViewFollows;
    case 0x42b1dc: return Moment::PictureDone;
    case 0x42b301: return Moment::StepWaits;
    default: return Moment::None;
    }
}
} // namespace ijh::port::level

namespace ijh::port::level::outside {
using guest::to_guest;
namespace {
struct Registers { uint32_t eax = 0, edx = 0, ebx = 0, ecx = 0; };
uint32_t go(addr where, Registers from = {}, std::initializer_list<uint32_t> stack = {}) {
    guest::Regs r{};
    r.eax = from.eax; r.edx = from.edx; r.ebx = from.ebx; r.ecx = from.ecx;
    return guest::call_with(where, r, stack);
}
// A sound is held in memory while something is done with it.
template <class F> auto with_sound(uint16_t number, F f) {
    const addr sound = go(0x426970, {.eax = number});
    struct Release { uint16_t number; ~Release() { go(0x426990, {.eax = number}); } } release{number};
    return f(sound);
}
} // namespace

void pause_sounds() { go(0x427474); }
void end_sounds() { go(0x426678); }
void stop_track() { go(0x417bc0); }
void play_track(int32_t number) { go(0x417ea0, {.eax = uint32_t(number)}); }
void keep_track_playing() { go(0x417c88, {.eax = ref<uint32_t>(0x459e2c)}); }
bool load_sound(char* name, uint16_t& number) { return go(0x42668c, {.eax = to_guest(name), .edx = to_guest(&number)}); }
void drop_sound(uint16_t number) { go(0x4268d4, {.eax = number}); }
const char* sound_name(uint16_t number) { return ptr<const char>(go(0x426994, {.eax = number})); }
uint16_t repetitions(uint16_t sound) {
    return with_sound(sound, [](addr s) {
        constexpr uint32_t kPlaying = 4;
        const uint16_t left = uint16_t(go(0x427350, {.eax = s}));
        return go(0x4273c8, {.eax = s}) == kPlaying && left != 1 ? left : kNoNumber;
    });
}
void repeat_silently(uint16_t sound, uint16_t times) {
    with_sound(sound, [&](addr s) { go(0x4271c8, {.eax = s, .edx = times}); go(0x4273f8, {.eax = s, .edx = 0}); });
}
void play_film(addr name) { go(0x427bc4, {.eax = name}); }

void begin_loading_picture() { go(0x42bdc0); }
void show_loading() { go(0x42ba4c); }
void wait_after_loading() { go(0x42bb8c); }

bool make_buffer(uint32_t width, uint32_t height, addr buffer) { return go(0x42d158, {.eax = width, .edx = height, .ebx = buffer}); }
void drop_buffer(addr buffer) { go(0x42ea6c, {.eax = buffer}); }
void draw_to(addr buffer) { go(0x42ef30, {.eax = buffer}); }
void draw_to_screen() { go(0x42ef1c); }
void lock_screen_for_level() { go(0x42d17c, {.eax = 1}); }
void lock_screen() { go(0x42eddc); }
void unlock_screen() { go(0x42ee94); }
void lock(addr buffer) { go(0x42ede4, {.eax = buffer}); }
void unlock(addr buffer) { go(0x42ee9c, {.eax = buffer}); }
void show_picture() { go(0x42e77c); }
void small_picture_of(addr buffer, Surface& to) {
    const script::Buffer& b = ref<script::Buffer>(buffer);
    const uint32_t w = uint16_t(b.width), h = uint16_t(b.height);
    go(0x4301b8, {.eax = b.pixels, .edx = w}, {w, h, kPreviewSide, kPreviewSide, to_guest(&to)});
}
Keys keys() {
    constexpr addr kIsDown = 0x468dd0, kEnter = 0x1c, kSpace = 0x39;      // by the keys' scan codes
    return {ref<uint8_t>(kIsDown + kSpace) != 0, ref<uint8_t>(kIsDown + kEnter) != 0};
}

void follow_view() { const During now(Moment::ViewFollows); go(0x42a910); }
// While versions are compared, each is called where the original has it, so that it is compared by itself.
void draw_map() {
    if (rehearsal::comparing()) go(0x42b590, {.eax = uint32_t(camera_x()), .edx = uint32_t(camera_y()), .ebx = to_guest(&map_at(0))});
    else draw_level_map(camera_x(), camera_y(), port::map());
}
void draw_objects() { if (rehearsal::comparing()) go(0x410130); else draw_level_objects(); }
void paint() { if (rehearsal::comparing()) go(0x4315e4); else paint_picture(); }
void empty_picture() { if (rehearsal::comparing()) go(0x431744); else port::empty_picture(); }
void draw_display() { go(0x410e20); }
void step_objects_and_scripts() { go(0x410e58); }
void save(int slot, addr name, addr picture) { go(0x4298c0, {.eax = uint32_t(slot), .edx = name, .ebx = picture}); }
void load(int slot) { go(0x429ad8, {.eax = uint32_t(slot)}); }
void enter(addr name) { go(0x428ff4, {.eax = name}); }
void leave() { go(0x4294b4); }
void read(LevelText& t, bool state_follows) { go(0x42875c, {.eax = to_guest(&t), .edx = state_follows}); }
void read_state_from(File& f) { go(0x428428, {.eax = to_guest(&f)}); }
void write_state_to(File& f) { go(0x4281c4, {.eax = to_guest(&f)}); }

// The rest of the program has left the addresses of its dialogs here.
bool ask_where_to_save(Surface& picture, addr slot, addr name) { return go(ref<addr>(0x51240c), {.eax = to_guest(&picture), .edx = slot, .ebx = name}); }
bool ask_what_to_load(Surface& picture, addr slot) { return go(ref<addr>(0x5123b0), {.eax = to_guest(&picture), .edx = slot}); }
void ask_for_options() { go(ref<addr>(0x512370)); }

uint32_t ticks() { return go(0x427760); }

std::vector<Entry> list(const std::string& pattern) {
    constexpr uint32_t kNone = ~0u, kFolder = 0x10;
#pragma pack(push, 1)
    struct Found { uint32_t attributes; uint8_t times_and_size[40]; char name[260], alternate[14]; };
#pragma pack(pop)
    static_assert(sizeof(Found) == 318);
    static thread_local const addr place = guest::alloc(sizeof(Found)), text = guest::alloc(0x200);
    const Found& found = ref<Found>(place);
    std::vector<Entry> all;
    std::strncpy(ptr<char>(text), pattern.c_str(), 0x1ff);
    const uint32_t search = guest::call(ref<addr>(0x43f4f0), {text, place});
    if (search == kNone) return all;
    do all.push_back({found.name, (found.attributes & kFolder) != 0}); while (guest::call(ref<addr>(0x43f4f4), {search, place}));
    guest::call(ref<addr>(0x43f4ec), {search});
    return all;
}
} // namespace ijh::port::level::outside
