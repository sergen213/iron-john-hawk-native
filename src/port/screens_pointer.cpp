// The mouse and the pointer it moves. The program can record what the mouse did and replay it.
#include "port/screens.h"
#include "port/screens_files.h"
#include "port/screens_watch.h"
#include "port/script_engine.h"
#include <algorithm>
#include <utility>

namespace ijh::port::screen {
using namespace guest;
namespace {
#pragma pack(push, 1)
struct Moment { uint16_t buttons; int16_t dx, dy; bool operator==(const Moment&) const = default; };        // buttons: 1 left, 2 right
struct Header { uint32_t version, device; int16_t x, y, x0, x1, y0, y1; };     // of a recording; after it: mark, how many times, moment, and again
struct State {                            // 0x46939c
    uint32_t count_place;                 // in the recording that is being made, of the last moment's number of times
    addr replay, recording;               // files
    uint32_t unused, device;              // device: there is a mouse
    int16_t last_dx, last_dy;             // recorded
    uint16_t last_buttons;
    int16_t times;
    Moment replayed;
    int16_t times_left;
    int16_t y;                            // 0x4693c0
    uint16_t buttons;
    int16_t x;
    int16_t y1, y0, x1, x0;               // where it may go
    int16_t dy, dx;
    uint8_t replaying, records;
};
#pragma pack(pop)
static_assert(sizeof(Header) == 20 && offsetof(State, last_dx) == 0x14 && offsetof(State, y) == 0x24 && offsetof(State, dx) == 0x34 && offsetof(State, records) == 0x37);
constexpr uint16_t kMark = 0xeeee;
constexpr addr kState = 0x46939c, kPicture = 0x46935c, kPictureName = 0x44a9e4;
constexpr addr kOpenMouse = 0x40bb34, kCloseMouse = 0x40bc5c, kReadMouse = 0x40bd8c, kDrawPointer = 0x40c754;   // called there, for the comparison
State& state() { return ref<State>(kState); }
uint32_t& started() { return ref<uint32_t>(0x4467f8); }
int32_t& users() { return ref<int32_t>(0x4467fc); }                // pages that show the pointer, one above the other
int32_t& hidden() { return ref<int32_t>(0x446800); }               // so many times
uint32_t& loaded() { return ref<uint32_t>(0x469358); }
Pointer& place() { return ref<Pointer>(0x469388); }

void failed(const char* what) { engine::give_up(what); }
constexpr const char *kNotWritten = "The movements of the mouse cannot be written.", *kNotRead = "The movements of the mouse cannot be read.";
void need(bool good, const char* what) { if (!good) failed(what); }

void read_moment() {
    State& s = state();
    need(file::read(s.replay, s.times_left), kNotRead);
    Moment m;
    need(file::read(s.replay, m), kNotRead);
    s.replayed = m;
}
void write_times() {                      // of the last moment, into the place that was left for it
    State& s = state();
    const uint32_t end = file::tell(s.recording);
    file::seek(s.recording, s.count_place);
    need(file::write(s.recording, s.times), kNotWritten);
    file::seek(s.recording, end);
}
void write_moment() {
    State& s = state();
    need(file::write(s.recording, kMark), kNotWritten);
    s.count_place = file::tell(s.recording);
    need(file::write(s.recording, s.times), kNotWritten);
    need(file::write(s.recording, Moment{s.buttons, s.dx, s.dy}), kNotWritten);
}
void remember_moment() {
    State& s = state();
    s.last_buttons = s.buttons; s.last_dx = s.dx; s.last_dy = s.dy;
    s.times = 1;
}
void read_mouse() {
    State& s = state();
    if (s.replaying) {
        if (--s.times_left == 0) {
            uint16_t mark = 0;
            need(file::read(s.replay, mark), kNotRead);
            need(mark == kMark, kNotRead);
            read_moment();
        }
        s.buttons = s.replayed.buttons; s.dx = s.replayed.dx; s.dy = s.replayed.dy;
    } else {
        const platform::Mouse m = platform::read_mouse();
        s.dx = m.dx; s.dy = m.dy;
        s.buttons = uint16_t(m.left | m.right << 1);
    }
    s.x = int16_t(s.x + s.dx); s.y = int16_t(s.y + s.dy);
    if (s.x < s.x0) s.x = s.x0;
    if (s.x > s.x1) s.x = s.x1;
    if (s.y < s.y0) s.y = s.y0;
    if (s.y > s.y1) s.y = s.y1;
    if (!s.records) return;
    if (s.times != -1 && s.buttons == s.last_buttons && s.dx == s.last_dx && s.dy == s.last_dy) { ++s.times; return; }
    write_times();
    write_moment();
    remember_moment();
}
void take_place() { place() = {.y = pointer_y(), .x = pointer_x()}; }
void draw_pointer() { if (loaded() && !hidden()) engine::draw_picture(place().x, place().y, kPicture); }
void read_place() { engine::call(kReadMouse); take_place(); }
void update_pointer() { read_place(); engine::call(kDrawPointer); }

void show_pointer() {
    take_place();
    if (++users() != 1) return;
    engine::call(0x42f5b0, {.eax = kPictureName, .edx = kPicture});
    loaded() = 1; hidden() = 0;
}
void drop_pointer() {
    if (--users()) return;
    engine::call(0x42f718, {.eax = kPicture});
    loaded() = 0;
}

void vary(std::mt19937& r, Regs&) {
    State& s = state();
    const auto some = [&](int from, int to) { return int16_t(from + int(r() % uint32_t(to - from + 1))); };
    s.replaying = r() % 3 == 0 || !ref<addr>(0x469398);           // without a mouse there is nothing else
    s.records = r() % 3 == 0;
    s.replay = 0x1000; s.recording = 0x2000;
    s.times_left = some(0, 3); s.times = some(-1, 2);
    s.x = some(-100, 800); s.y = some(-100, 500);
    s.x0 = some(-10, 300); s.x1 = some(200, 700); s.y0 = some(-10, 200); s.y1 = some(100, 420);
    s.last_buttons = uint16_t(r() % 4); s.last_dx = some(-1, 1); s.last_dy = some(-1, 1);
    s.replayed = {s.last_buttons, r() % 2 ? s.last_dx : some(-9, 9), s.last_dy};
    started() = r() % 4 != 0; users() = some(-1, 3); hidden() = r() % 3 == 0; loaded() = r() % 3 != 0;
}
void vary_file(std::mt19937& r, Regs& regs) { vary(r, regs); regs.eax = 0x3000; }
void on_read(Call&) { read_mouse(); }
void on_limit(Call& c) { limit_pointer(int16_t(c.r.eax), int16_t(c.r.edx), int16_t(c.r.ebx), int16_t(c.r.ecx)); }
void on_update(Call&) { update_pointer(); }
void on_draw(Call&) { draw_pointer(); }
void on_read_place(Call&) { read_place(); }
void on_show(Call&) { show_pointer(); }
void on_drop(Call&) { drop_pointer(); }
void on_hide(Call& c) { hidden() += c.r.eax ? 1 : -1; }
void on_record(Call& c) { record_pointer(ptr<resource::File>(c.r.eax)); }
void on_end_recording(Call&) { end_recording(); }
void on_replay(Call& c) { replay_pointer(ptr<resource::File>(c.r.eax)); }
void on_end_replay(Call&) { end_replay(); }

// Never needed: 0x40ba50 lets go of the mouse and takes it again when another program becomes active; here the window takes care of that. Nothing calls 0x40c770.
constexpr Function kFunctions[] = {
    {.where = 0x40bb34, .name = "open the mouse", .run = [](Call&) { platform::open_mouse(); state().device = 1; }, .prologue = 5, .result = 0, .prove = not_compared, .shown_by = 0x40bd8c},
    {.where = 0x40bc5c, .name = "close the mouse", .run = [](Call&) { platform::close_mouse(); }, .prologue = 10, .result = 0, .prove = not_compared, .shown_by = 0x40bd8c},
    {.where = 0x40bcb8, .name = "start the pointer", .run = [](Call&) { start_pointer(); }, .prologue = 8, .result = 0, .prove = not_compared, .shown_by = 0x40bd8c},
    {.where = 0x40bd20, .name = "end the pointer", .run = [](Call&) { end_pointer(); }, .prologue = 8, .result = 0, .prove = not_compared, .shown_by = 0x40bd8c},
    {.where = 0x40bd8c, .name = "read the mouse now", .run = on_read, .prologue = 5, .result = 0, .prove = proof<0x40bd8c, on_read, 0, vary, 10000>},
    {.where = 0x40c290, .name = "limit the pointer to an area", .run = on_limit, .prologue = 7, .result = 0, .prove = proof<0x40c290, on_limit>},
    {.where = 0x40c2ac, .name = "record the mouse", .run = on_record, .prologue = 6, .result = 0, .prove = proof<0x40c2ac, on_record, 0, vary_file>},
    {.where = 0x40c444, .name = "end the recording of the mouse", .run = on_end_recording, .prologue = 7, .result = 0, .prove = proof<0x40c444, on_end_recording, 0, vary>},
    {.where = 0x40c4c8, .name = "replay the mouse", .run = on_replay, .prologue = 6, .result = 0, .prove = proof<0x40c4c8, on_replay, 0, vary_file>},
    {.where = 0x40c63c, .name = "end the replay of the mouse", .run = on_end_replay, .prologue = 7, .result = 0, .prove = proof<0x40c63c, on_end_replay, 0, vary>},
    {.where = 0x40c694, .name = "show the pointer from now on", .run = on_show, .prologue = 6, .result = 0, .prove = proof<0x40c694, on_show, 0, vary>},
    {.where = 0x40c6ec, .name = "show no pointer any more", .run = on_drop, .prologue = 7, .result = 0, .prove = proof<0x40c6ec, on_drop, 0, vary>},
    {.where = 0x40c734, .name = "read the mouse and draw the pointer", .run = on_update, .prologue = 5, .result = 0, .prove = proof<0x40c734, on_update, 0, vary>},
    {.where = 0x40c754, .name = "draw the pointer again", .run = on_draw, .prologue = 8, .result = 0, .prove = proof<0x40c754, on_draw, 0, vary>},
    {.where = 0x40c820, .name = "read the place of the pointer", .run = on_read_place, .prologue = 5, .result = 0, .prove = proof<0x40c820, on_read_place, 0, vary>},
    {.where = 0x40c800, .name = "x of the pointer", .run = [](Call& c) { c.r.eax = uint32_t(place().x); }, .prologue = 5},
    {.where = 0x40c808, .name = "y of the pointer", .run = [](Call& c) { c.r.eax = uint32_t(place().y); }, .prologue = 5},
    {.where = 0x40c810, .name = "left button of the mouse", .run = [](Call& c) { c.r.eax = left_button(); }, .prologue = 6},
    {.where = 0x40c85c, .name = "hide the pointer", .run = on_hide, .prologue = 7, .result = 0, .prove = proof<0x40c85c, on_hide, 0, vary>},
};
} // namespace

void limit_pointer(int x0, int y0, int x1, int y1) {
    State& s = state();
    s.x0 = int16_t(x0); s.y0 = int16_t(y0); s.x1 = int16_t(x1); s.y1 = int16_t(y1);
}
void start_pointer() { engine::call(kOpenMouse); started() = 1; }
void end_pointer() {                      // the original forgets to end a recording: it calls the functions below too late, when nothing is started any more
    if (std::exchange(started(), 0)) engine::call(kCloseMouse);
}
void record_pointer(resource::File* to) {
    State& s = state();
    s.recording = to_guest(to);
    need(file::write(s.recording, Header{1, s.device, s.x, s.y, s.x0, s.x1, s.y0, s.y1}), kNotWritten);
    remember_moment();
    write_moment();
    s.records = 1;
}
void end_recording() {
    if (!started() || !state().records) return;
    write_times();
    state().recording = 0; state().records = 0;
}
void replay_pointer(resource::File* from) {
    State& s = state();
    engine::call(kCloseMouse);
    s.replay = to_guest(from);
    Header h{};
    need(file::read(s.replay, h), kNotRead);
    need(h.version == 1, kNotRead);
    s.device = h.device; s.x = h.x; s.y = h.y; s.x0 = h.x0; s.x1 = h.x1; s.y0 = h.y0; s.y1 = h.y1;
    uint16_t mark = 0;
    const bool good = file::read(s.replay, mark);
    need(good && mark == kMark, kNotRead);
    read_moment();
    s.replaying = 1;
}
void end_replay() {
    if (!started() || !state().replaying) return;
    engine::call(kOpenMouse);
    state().replay = 0; state().replaying = 0;
}
std::span<const Function> pointer_functions() { return kFunctions; }
} // namespace ijh::port::screen
