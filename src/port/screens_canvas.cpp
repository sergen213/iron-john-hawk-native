// The buffers that the game draws to, and how they come onto the screen. The screen has two: one is shown, the next one is drawn, and show() exchanges them.
#include "port/screens.h"
#include "port/screens_watch.h"
#include "port/script_engine.h"
#include <algorithm>
#include <cstring>
#include <utility>

namespace ijh::port::platform { void on_window_message(guest::Call&); }        // screens_platform.cpp
namespace ijh::port::screen {
using namespace guest;
namespace {
constexpr addr kLock = 0x42ede4, kUnlock = 0x42ee9c, kSetTarget = 0x42ef30;
Buffer& buffer(addr a) { return ref<Buffer>(a); }

void refresh() { // [0x42da34]
    if (!target()) { canvas() = {}; return; }
    const Buffer& b = buffer(target());
    canvas() = {.pitch = b.pitch, .pixels = b.pixels, .w = b.w, .h = b.h, .locks = b.locks, .left = b.left, .top = b.top, .right = b.right, .bottom = b.bottom};
}
void set_target(addr b) { target() = b; refresh(); }
// By their addresses, so that a comparison notices them.
void lock_other(const Buffer& b) { engine::call(kLock, {.eax = to_guest(&b)}); }
void unlock_other(const Buffer& b) { engine::call(kUnlock, {.eax = to_guest(&b)}); }

void start_buffer(Buffer& b, platform::Picture picture) { // [0x42d9d4]
    b = {};
    b.link.value = engine::take_memory(sizeof(Link));
    *b.link = {.picture = picture, .is_part = 0, .x = 0, .y = 0, .whole = 0};
    lock_other(b);                        // to learn its size
    unlock_other(b);
    b.right = b.w - 1; b.bottom = b.h - 1;
}
void make_buffer(Buffer& b, int w, int h) { start_buffer(b, platform::make_picture(w, h)); }       // [0x42e914]
void drop_buffer(Buffer& b) {
    if (!b.link) return;
    if (!b.link->is_part) platform::drop_picture(std::exchange(b.link->picture, 0));
    engine::give_back(b.link.value);
    b = {};
}

// Whole buffers can only be shown or copied while nobody has locked them. These two give a number of locks back and take them again.
int unlock_for_copy(const Buffer& b) {
    int n = 0;
    if (b.locks > 0) do unlock_other(b); while (++n < b.locks);    // as in the original: the count goes down meanwhile, so half of them stay
    return n;
}
void lock_after_copy(const Buffer& b, int n) { while (n-- > 0) lock_other(b); }
int unlock_for_show(Buffer& b) {
    const int n = b.locks;
    if (n > 0) { b.locks = 1; unlock_other(b); }
    return n;
}
void lock_after_show(Buffer& b, int n) { if (n > 0) { lock_other(b); b.locks = n; } }

void show() {
    leave_if_ended();
    const Buffer* b = &buffer(target());
    const auto on_screen = [&] { return b == &next_buffer() || b == &shown_buffer(); };
    while (!on_screen() && b->link->is_part) b = &buffer(b->link->whole);
    if (!on_screen()) return;
    const int shown_locks = unlock_for_show(shown_buffer()), next_locks = unlock_for_show(next_buffer());
    platform::show(shown_buffer().link->picture);
    lock_after_show(next_buffer(), next_locks);
    lock_after_show(shown_buffer(), shown_locks);
}
// Both copies leave out the last column and row, as in the original.
void copy_whole(const Buffer& to, const Buffer& from) { platform::copy(to.link->picture, from.link->picture, shown_buffer().w - 1, shown_buffer().h - 1); }
void copy_screen(Buffer& to) {            // what is shown, not what has been drawn since
    const int shown_locks = unlock_for_copy(shown_buffer()), next_locks = unlock_for_copy(next_buffer());
    make_buffer(to, canvas().w, canvas().h);
    copy_whole(to, shown_buffer());
    lock_after_copy(shown_buffer(), shown_locks);
    lock_after_copy(next_buffer(), next_locks);
}
void repeat_shown() {                     // so that the next picture begins as the one that is shown
    const int shown_locks = unlock_for_copy(shown_buffer()), next_locks = unlock_for_copy(next_buffer());
    copy_whole(next_buffer(), shown_buffer());
    lock_after_copy(shown_buffer(), shown_locks);
    lock_after_copy(next_buffer(), next_locks);
}

// ---- start and end ------------------------------------------------------------------------------------------------------------------------------------
struct Mode { addr name; int32_t w, h; };
const Mode& mode(int n) { return ref<Mode>(0x4470b0 + addr(n) * addr(sizeof(Mode))); }    // the first one is the only one in use
void set_colours() {                      // where the 5 bits of red, green and blue go; green has one more
    ref<int32_t>(0x512ab0) = 11; ref<int32_t>(0x512aa8) = 6; ref<int32_t>(0x512aac) = 0;
    ref<uint8_t>(0x447079) = 3;           // the original's number for this format
}
void open(int number) {
    const Mode& m = mode(number);
    const platform::Screen s = platform::open_screen(m.w, m.h);
    start_buffer(shown_buffer(), s.shown);
    start_buffer(next_buffer(), s.next);
    ref<int8_t>(0x447078) = int8_t(number);
    set_colours();
    Buffer& b = screen_buffer();
    b = {.pixels = 0, .pitch = 0, .w = m.w, .h = m.h, .left = 0, .top = 0, .right = m.w - 1, .bottom = m.h - 1, .locks = 0, .link = {engine::take_memory(sizeof(Link))}};
    *b.link = {.picture = 0, .is_part = 1, .x = 0, .y = 0, .whole = to_guest(&next_buffer())};
    set_target(to_guest(&b));
}
void close() {
    if (!std::exchange(ref<uint32_t>(0x447070), 0)) return;
    set_target(0);
    drop_buffer(screen_buffer());
    engine::give_back(std::exchange(next_buffer().link.value, 0));             // its pixels belong to the shown one
    const platform::Picture shown = shown_buffer().link->picture;
    engine::give_back(shown_buffer().link.value);
    shown_buffer() = {};
    platform::close_screen(shown);
}

// ---- for the comparison -------------------------------------------------------------------------------------------------------------------------------
void parts(const Regs& r, std::vector<Function::Output>& out) {
    for (addr a = r.eax; a; a = buffer(a).link && buffer(a).link->is_part ? buffer(a).link->whole : 0) { out.push_back({a, sizeof(Buffer)}); out.push_back({buffer(a).link.value, sizeof(Link)}); }
}
void given(const Regs& r, std::vector<Function::Output>& out) { out.push_back({r.eax, sizeof(Buffer)}); }
struct Invented { Buffer buffers[3]; Link links[3]; };
Invented& invented() { static const addr a = alloc(sizeof(Invented)); return ref<Invented>(a); }
// Buffers of which the later ones are parts of those before, any of which may be the target.
void vary_buffers(std::mt19937& random, Regs& r) {
    Invented& v = invented();
    const platform::Picture picture = shown_buffer().link->picture;
    for (int n = 0; n < 3; ++n) {
        const bool part = n && random() % 2;
        v.links[n] = {part ? 0 : picture, part, 0, 0, part ? to_guest(&v.buffers[random() % uint32_t(n)]) : 0};
        v.buffers[n] = {uint32_t(random() % 9999 * 4), uint32_t(random() % 3000), int(random() % 900), int(random() % 900), int(random() % 9), int(random() % 9), int(random() % 900), int(random() % 900), int(random() % 4), {to_guest(&v.links[n])}};
    }
    shown_buffer().locks = int(random() % 4); next_buffer().locks = int(random() % 4);
    r.eax = to_guest(&v.buffers[random() % 3]);
    const addr any[] = {r.eax, to_guest(&v.buffers[random() % 3]), to_guest(&screen_buffer()), to_guest(&next_buffer()), to_guest(&shown_buffer())};
    target() = any[random() % 5];
}
void vary_size(std::mt19937& random, Regs& r) {
    vary_buffers(random, r);
    r.ebx = r.eax; r.eax = random() % 2000; r.edx = random() % 2000;
}
void at_ebx(const Regs& r, std::vector<Function::Output>& out) { out.push_back({r.ebx, sizeof(Buffer)}); }
bool same_but_link(const Buffer& a, Buffer b) { b.link = a.link; return std::memcmp(&a, &b, sizeof a) == 0; }
// The original opens the screen; ours then has to make the same of its two pictures.
bool prove_open(Call& c, addr original) {
    c.r.eax = call_with(original, c.r);
    Buffer& b = ref<Buffer>(alloc(sizeof(Buffer)));
    bool good = true;
    for (const Buffer* other : {&shown_buffer(), &next_buffer()}) {
        start_buffer(b, other->link->picture);
        good &= same_but_link(*other, b);
        engine::give_back(b.link.value);
    }
    guest::free(to_guest(&b));
    const Mode& m = mode(0);
    const PixelFormat was = screen_format();
    const uint8_t format = ref<uint8_t>(0x447079);
    set_colours();
    const PixelFormat is = screen_format();
    return good && was.red == is.red && was.green == is.green && was.blue == is.blue && format == ref<uint8_t>(0x447079) && target() == to_guest(&screen_buffer())
        && same_but_link(screen_buffer(), {.pixels = 0, .pitch = 0, .w = m.w, .h = m.h, .left = 0, .top = 0, .right = m.w - 1, .bottom = m.h - 1, .locks = 0, .link = {}})
        && screen_buffer().link->x == 0 && screen_buffer().link->y == 0;
}

void on_lock(Call& c) { lock(buffer(c.r.eax)); }
void on_unlock(Call& c) { unlock(buffer(c.r.eax)); }
void on_lock_target(Call& c) { lock_other(buffer(target())); c.r.eax = 1; }
void on_unlock_target(Call&) { unlock_other(buffer(target())); }
void on_show(Call&) { show(); }
void on_make(Call& c) { make_buffer(buffer(c.r.ebx), int(c.r.eax), int(c.r.edx)); c.r.eax = 1; }
void on_drop(Call& c) { drop_buffer(buffer(c.r.eax)); }
void on_copy(Call& c) { copy_screen(buffer(c.r.eax)); c.r.eax = 1; }
void on_repeat(Call&) { repeat_shown(); }
void on_target(Call& c) { set_target(c.r.eax); }
void on_screen_target(Call&) { engine::call(kSetTarget, {.eax = to_guest(&screen_buffer())}); }

// Goes with them: 0x42d0d0 0x42d0e8 0x42d9b0 0x42d9d4 0x42da34 0x42dc28 0x42dd48 0x42dde4 0x42e048 0x42e914 0x42e9f0
// Never needed: 0x42e2b0 opens a window instead of the whole screen, which nothing asks for; 0x42e700 is for pictures that Windows takes away and 0x42d19c for
// its error numbers, and there is neither here; 0x42d100 logs for a setting that only our own trace level turns on.
constexpr Function kFunctions[] = {
    {.where = 0x42ede4, .name = "lock a buffer to draw", .run = on_lock, .prologue = 7, .result = 0, .prove = proof<0x42ede4, on_lock, 0, vary_buffers, 5000, parts>},
    {.where = 0x42ee9c, .name = "unlock a buffer after drawing", .run = on_unlock, .prologue = 6, .result = 0, .prove = proof<0x42ee9c, on_unlock, 0, vary_buffers, 5000, parts>},
    {.where = 0x42eddc, .name = "lock the target", .run = on_lock_target, .prologue = 5, .result = 0, .prove = proof<0x42eddc, on_lock_target>},
    {.where = 0x42ee94, .name = "unlock the target", .run = on_unlock_target, .prologue = 5, .result = 0, .prove = proof<0x42ee94, on_unlock_target>},
    {.where = 0x42d17c, .name = "lock the target for scripts", .run = on_lock_target, .prologue = 6, .prove = proof<0x42d17c, on_lock_target, ~0u>},
    {.where = 0x42d158, .name = "make a buffer", .run = on_make, .prologue = 5, .prove = proof<0x42d158, on_make, ~0u, vary_size, 2000, at_ebx>},
    {.where = 0x42ea6c, .name = "drop a buffer after use", .run = on_drop, .prologue = 5, .result = 0, .prove = proof<0x42ea6c, on_drop, 0, vary_buffers, 2000, parts>},
    {.where = 0x42e77c, .name = "show the next picture", .run = on_show, .prologue = 5, .result = 0, .prove = proof<0x42e77c, on_show, 0, vary_buffers>},
    {.where = 0x42eb8c, .name = "copy the picture", .run = on_copy, .prologue = 6, .prove = proof<0x42eb8c, on_copy, ~0u, vary_buffers, 2000, given>},
    {.where = 0x42ece4, .name = "repeat the shown picture", .run = on_repeat, .prologue = 7, .result = 0, .prove = proof<0x42ece4, on_repeat, 0, vary_buffers>},
    {.where = 0x42ef30, .name = "draw to another buffer", .run = on_target, .prologue = 8, .result = 0, .prove = proof<0x42ef30, on_target, 0, vary_buffers>},
    {.where = 0x42ef1c, .name = "draw to the screen again", .run = on_screen_target, .prologue = 5, .result = 0, .prove = proof<0x42ef1c, on_screen_target, 0, vary_buffers>},
    {.where = 0x42d8b4, .name = "start the screen", .run = [](Call&) { platform::start_screen(); ref<uint32_t>(0x447070) = 1; }, .prologue = 7, .result = 0, .prove = not_compared, .shown_by = 0x42e55c},
    {.where = 0x42e55c, .name = "open the screen", .run = [](Call& c) { open(int8_t(c.r.eax)); }, .prologue = 5, .result = 0, .prove = prove_open},
    {.where = 0x42e668, .name = "close the screen", .run = [](Call&) { close(); }, .prologue = 6, .result = 0, .prove = not_compared, .shown_by = 0x42e55c},
    {.where = 0x42dad0, .name = "window procedure", .run = platform::on_window_message, .prologue = 7, .stack_arguments = 4, .callee_pops = true, .prove = not_compared, .shown_by = 0x42e55c},
};
} // namespace

void lock(Buffer& b) {
    if (b.link->is_part) {
        const Buffer& whole = buffer(b.link->whole);
        lock_other(whole);
        b.pixels = whole.pixels; b.pitch = whole.pitch;
    } else if (!b.locks) {
        const platform::Pixels p = platform::lock(b.link->picture);
        b.pixels = p.at; b.pitch = uint32_t(p.pitch); b.w = p.w; b.h = p.h;
    }
    ++b.locks;
    if (to_guest(&b) == target()) refresh();
}
void unlock(Buffer& b) {
    --b.locks;
    if (b.link->is_part) unlock_other(buffer(b.link->whole));
    else if (!b.locks) platform::unlock(b.link->picture);
    if (!b.locks) { b.pixels = 0; b.pitch = 0; }
    if (to_guest(&b) == target()) refresh();
}
Functions canvas_functions() { return listed<kFunctions>(); }
} // namespace ijh::port::screen
