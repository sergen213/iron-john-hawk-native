// The keyboard: which keys are down, what is typed, and recordings of both that count the calls of read_keyboard and not the time.
#include "core/log.h"
#include "port/media.h"
#include "port/media_calls.h"
#include "port/media_keyboard.h"
#include "port/media_trial.h"
#include <algorithm>
#include <cstring>
#include <string_view>
#include <utility>

namespace ijh::port::medium {
using namespace guest;

namespace {
enum : uint8_t { Normal = 1, Extended = 2 };                  // of each code there may be two keys, for example both Enter keys
enum Modifier : uint8_t { ShiftHeld = 1, CapsLock = 2, NumLock = 4 };
enum Code : uint8_t { LeftShift = 0x2a, RightShift = 0x36, CapsKey = 0x3a, NumKey = 0x45, Released = 0x80, ExtendedFollows = 0xe0 };
constexpr uint32_t kRecordingVersion = 7;
constexpr uint16_t kPacketMark = 0x8888;

uint32_t& started() { return ref<uint32_t>(0x446530); }
uint32_t& extended_follows() { return ref<uint32_t>(0x4467e8); } // the last code was ExtendedFollows
uint8_t& modifiers() { return ref<uint8_t>(0x468ef0); }
Listeners& listeners() { return ref<Listeners>(0x468b40); }

// Recordings: what has come since the last step, and how many steps in a row the same has come.
struct Packet { uint8_t codes[0x100]; };
struct Recording {
    addr& file;
    int32_t& place_of_count;                                  // in the file, for the number of repeats, which is known only afterwards
    uint16_t &repeats, &size;                                 // of the last packet
    uint8_t& on;
    Packet &last, &present;
};
Recording recording() {
    return {ref<addr>(0x468ed0), ref<int32_t>(0x468edc), ref<uint16_t>(0x468ee4), ref<uint16_t>(0x468ee6), ref<uint8_t>(0x468eee), ref<Packet>(0x468a40), ref<Packet>(0x4691f4)};
}
struct Replay {
    addr& file;
    uint16_t &repeats, &size;
    uint8_t& on;
    Packet& present;
};
Replay replay() { return {ref<addr>(0x468ee0), ref<uint16_t>(0x468eec), ref<uint16_t>(0x468ee8), ref<uint8_t>(0x468eef), ref<Packet>(0x468b50)}; }

// Files of the game, by address because their functions may still be original.
bool read(addr file, addr to, uint32_t size) { return call(0x418c78, {.eax = to, .ecx = file, .edx = size, .ebx = 1}) == 1; }
uint32_t read_bytes(addr file, addr to, uint32_t count) { return call(0x418c78, {.eax = to, .ecx = file, .edx = 1, .ebx = count}); }
void write_items(addr file, const void* from, uint32_t size, uint32_t count) {
    if (call(0x418d08, {.eax = to_guest(from), .ecx = file, .edx = size, .ebx = count}) != count) give_up("KEY: Error saving keyboard status.");
}
template <class T> void write(addr file, T value) {
    const engine::Shared<T> v(value);
    write_items(file, ptr(v.at()), sizeof(T), 1);
}
int32_t tell(addr file) { return int32_t(call(0x418c58, {.eax = file})); }
void seek(addr file, int32_t to) { call(0x418c00, {.eax = file, .edx = uint32_t(to)}); }

void write_repeats() {
    const Recording r = recording();
    const int32_t end = tell(r.file);
    seek(r.file, r.place_of_count);
    write(r.file, r.repeats);
    seek(r.file, end);
}
void begin_packet() {
    const Recording r = recording();
    write(r.file, kPacketMark);
    r.place_of_count = tell(r.file);
    write(r.file, r.repeats);                                 // replaced later
}
void read_packet() {
    const Replay r = replay();
    const engine::Shared<uint16_t> mark;
    if (!read(r.file, mark.at(), 2)) { give_up("KEY: End of stream reached."); return; }
    if (*mark != kPacketMark) give_up("KEY: Invalid data from keyboard stream.");
    if (!read(r.file, to_guest(&r.repeats), 2) || !read(r.file, to_guest(&r.size), 2) || read_bytes(r.file, to_guest(&r.present), r.size) != r.size)
        give_up("KEY: Corrupted keyboard read file detected.");
}
void record() {
    const Recording r = recording();
    const auto size = keys::queue_size();
    std::memcpy(&r.present, keys::queue(), size);
    constexpr uint16_t kMost = 0xffff;
    // The original compares the whole buffers, so what an earlier, longer packet has left in them counts too.
    if (r.repeats == kMost || size != r.size || std::memcmp(&r.last, &r.present, sizeof(Packet)) != 0) {
        write_repeats();
        begin_packet();
        write(r.file, size);
        write_items(r.file, &r.present, 1, size);
        r.repeats = 0;
        r.size = size;
        std::memcpy(&r.last, &r.present, size);
    }
    ++r.repeats;
}
} // namespace

// ---- from the device to codes -------------------------------------------------------------------------------------------------
namespace keys {
constexpr int kCodes = 0x80;
constexpr uint16_t kRoom = 0x100;
uint16_t& queue_size() { return ref<uint16_t>(0x468eea); }
uint8_t* queue() { return ptr<uint8_t>(0x468c50); }
uint8_t* held() { return ptr<uint8_t>(0x468d50); }

namespace {
void add(uint8_t code) { if (queue_size() < kRoom) queue()[queue_size()++] = code; } // too many are lost
void change(uint8_t code, uint8_t which, bool down) {
    if (which == Extended) add(ExtendedFollows);
    held()[code] = down ? held()[code] | which : held()[code] & ~which;
    add(down ? code : code | Released);
}
} // namespace
void change(platform::Key k) { change(k.code & (kCodes - 1), k.code < kCodes ? Normal : Extended, k.down); }
void catch_up(const std::array<uint8_t, 256>& down) {
    for (int k = 0; k < kCodes; ++k)
        for (const uint8_t which : {Normal, Extended})
            if (const bool now = down[size_t(which == Normal ? k : k + kCodes)] & 0x80; now != bool(held()[k] & which)) change(uint8_t(k), which, now);
}
} // namespace keys

void start_keyboard() {
    std::memset(key_states(), 0, keys::kCodes);
    replay().on = recording().on = 0;
    keys::queue_size() = 0;
    listeners() = {{to_guest(&listeners())}, {to_guest(&listeners())}};
    modifiers() = uint8_t((platform::is_locked(platform::Lock::Num) ? NumLock : 0) | (platform::is_locked(platform::Lock::Caps) ? CapsLock : 0));
    platform::open_keyboard();
    const auto down = platform::held_keys();
    for (size_t k = 0; k < keys::kCodes; ++k) keys::held()[k] = uint8_t((down[k] & 0x80 ? Normal : 0) | (down[k + keys::kCodes] & 0x80 ? Extended : 0));
    std::memcpy(key_states(), keys::held(), keys::kCodes);
    started() = 1;
}
void end_keyboard() {
    if (!started()) return;
    end_replay();
    end_recording();
    platform::close_keyboard();
    started() = 0;
}

// ---- from codes to what the game sees ------------------------------------------------------------------------------------------
namespace {
char character_of(uint8_t code, uint8_t which) {
    // The keys of an American keyboard in the order of their codes [table at 0x446534].
    constexpr std::string_view kPlain("\0\x1b" "1234567890-=\b\tqwertyuiop[]\r\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ", 58), kShifted("\0\x1b!@#$%^&*()_+\b\tQWERTYUIOP{}\r\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ", 58);
    constexpr std::string_view kPad = "789-456+1230.";
    constexpr uint8_t kFirstOfPad = 0x47;
    const uint8_t held = which == Normal ? modifiers() : 0;
    if (code < kPlain.size()) {
        const char c = kPlain[code];
        const bool turned = held & CapsLock && c >= 'a' && c <= 'z';
        return bool(held & ShiftHeld) != turned ? kShifted[code] : c;
    }
    if (code < kFirstOfPad || code >= kFirstOfPad + kPad.size()) return '\0';
    const char c = kPad[code - kFirstOfPad];
    return c == '-' || c == '+' || held & NumLock ? c : '\0';
}
void type(char character, uint8_t code) {
    for (Listener* l = listeners().first.get(); to_guest(l) != to_guest(&listeners()); l = l->next.get()) {
        if (l->count >= l->room) continue;
        uint32_t at = l->first + l->count++;
        if (at >= l->room) at -= l->room;
        l->keys[at] = {character, code};
    }
}
void press(uint8_t code, uint8_t which) {
    key_states()[code] |= which;
    type(character_of(code, which), code);
    if (code == LeftShift || code == RightShift) modifiers() |= ShiftHeld;
    else if (code == CapsKey) modifiers() ^= CapsLock;
    else if (code == NumKey) modifiers() ^= NumLock;
}
void release(uint8_t code, uint8_t which) {
    key_states()[code] &= uint8_t(~which);
    if (!key_states()[LeftShift] && !key_states()[RightShift]) modifiers() &= uint8_t(~ShiftHeld);
}
void use_queue() {
    for (uint32_t n = 0; n < keys::queue_size(); ++n) {
        const uint8_t code = keys::queue()[n];
        if (!extended_follows() && code == ExtendedFollows) { extended_follows() = 1; continue; }
        const uint8_t which = std::exchange(extended_follows(), 0) ? Extended : Normal;
        if (code < Released) press(code, which);
        else release(uint8_t(code - Released), which);
    }
}
} // namespace
bool read_keyboard() {
    leave_if_ended();
    handle_window_messages();
    for (const platform::Key k : platform::take_keys()) keys::change(k);
    std::memcpy(ptr(0x468e50), key_states(), keys::kCodes);   // the states of the last step
    if (const Replay r = replay(); r.on) {                    // instead of what has really been pressed
        if (--r.repeats == 0) read_packet();
        keys::queue_size() = r.size;
        std::memcpy(keys::queue(), &r.present, r.size);
    }
    use_queue();
    if (recording().on) record();
    keys::queue_size() = 0;
    return true;
}
// One message for each call as long as the program is in front; otherwise it stays here until it is again.
void handle_window_messages() {
    do platform::handle_window_message(); while (!ref<uint32_t>(0x447080));
}

// ---- recordings ----------------------------------------------------------------------------------------------------------------
void begin_recording(addr file) {
    const Recording r = recording();
    r.file = file;
    write(file, kRecordingVersion);
    write_items(file, &modifiers(), 1, 1);
    write_items(file, key_states(), keys::kCodes, 1);
    r.repeats = 1;
    r.size = 0;
    begin_packet();
    write(file, r.size);
    r.on = 1;
}
void end_recording() {
    const Recording r = recording();
    if (!started() || !r.on) return;
    write_repeats();
    r.file = 0;
    r.on = 0;
}
void begin_replay(addr file) {
    const Replay r = replay();
    r.file = file;
    const engine::Shared<uint32_t> version;
    if (!read(file, version.at(), 4)) give_up("KEY: Error reading from keyboard stream.");
    if (*version != kRecordingVersion) give_up("KEY: Can only read version 7 keyboard files.");
    if (!read(file, to_guest(&modifiers()), 1) || !read(file, to_guest(key_states()), keys::kCodes)) give_up("KEY: Error reading keyboard status.");
    read_packet();
    r.on = 1;
}
void end_replay() {
    const Replay r = replay();
    if (!started() || !r.on) return;
    modifiers() = 0;
    r.on = 0;
    r.file = 0;
}

// ---- typing ----------------------------------------------------------------------------------------------------------------------
Listener* add_listener(uint32_t room) {
    const addr memory = take_memory(uint32_t(offsetof(Listener, keys)) + room * uint32_t(sizeof(Listener::keys)));
    if (!memory) return nullptr;
    Listener& l = ref<Listener>(memory);
    l.next = listeners().first;
    l.previous.value = to_guest(&listeners());
    l.next->previous.value = memory;                          // the list itself begins with the same two places
    listeners().first.value = memory;
    l.count = l.first = 0;
    l.room = room;
    return &l;
}
void remove_listener(Listener* l) {
    l->next->previous = l->previous;
    l->previous->next = l->next;
    addr memory = to_guest(l);
    give_back(memory);
}
bool has_typed(const Listener& l) { return l.count; }
bool take_typed(Listener& l, char* character, uint8_t* code) {
    if (!l.count) return false;
    if (character) *character = l.keys[l.first].character;
    if (code) *code = l.keys[l.first].code;
    --l.count;
    if (++l.first >= l.room) l.first = 0;
    return true;
}

// ---- the list of functions, with invented situations --------------------------------------------------------------------------
namespace {
using Random = std::mt19937;
void heap(const Call&, std::vector<Function::Output>& out) {
    if (!listeners().first) return;
    for (const Listener* l = listeners().first.get(); to_guest(l) != to_guest(&listeners()); l = l->next.get()) out.push_back({to_guest(l), uint32_t(offsetof(Listener, keys)) + l->room * 2});
}
addr some_listener(Random& r) {
    const uint32_t room = 1 + r() % 8;
    const addr a = trial::memory(uint32_t(offsetof(Listener, keys)) + room * 2);
    Listener& l = ref<Listener>(a);
    l.room = room; l.count = r() % (room + 1); l.first = r() % room;
    for (uint32_t n = 0; n < room; ++n) l.keys[n] = {char(r()), uint8_t(r())};
    l.next = listeners().first; l.previous.value = to_guest(&listeners());
    l.next->previous.value = a;
    listeners().first.value = a;
    return a;
}
void situation(Random& r, Call& c) {
    started() = r() % 8 != 0;
    extended_follows() = r() % 4 == 0;
    modifiers() = r() % 8;
    listeners() = {{to_guest(&listeners())}, {to_guest(&listeners())}};
    for (uint32_t n = r() % 4; n; --n) c.r.eax = some_listener(r);
    if (listeners().first.value == to_guest(&listeners())) c.r.eax = some_listener(r);
    const auto code = [&] { constexpr uint8_t kSpecial[] = {0xe0, 0x2a, 0x36, 0xaa, 0xb6, 0x3a, 0x45, 0x1d, 0x9d}; return r() % 3 ? kSpecial[r() % std::size(kSpecial)] : uint8_t(r()); };
    keys::queue_size() = r() % 5 == 0 ? 0x100 : r() % 12;
    for (int n = 0; n < keys::kRoom; ++n) keys::queue()[n] = code();
    for (int n = 0; n < keys::kCodes; ++n) { key_states()[n] = r() % 3 ? 0 : r() % 4; keys::held()[n] = key_states()[n]; }
    const Recording w = recording();
    w.on = r() % 2; w.file = 0x5000; w.repeats = r() % 4 ? r() % 5 : 0xffff; w.size = r() % 3 ? keys::queue_size() : r() % 12; w.place_of_count = r() % 1000;
    for (int n = 0; n < keys::kRoom; ++n) w.present.codes[n] = code();
    w.last = w.present;
    std::memcpy(&w.last, keys::queue(), w.size);              // often the same as before
    if (r() % 6 == 0) w.last.codes[r() % 256] ^= 1;
    const Replay p = replay();
    p.on = r() % 3 == 0; p.file = 0x6000; p.repeats = 1 + r() % 3; p.size = r() % 12;
    for (int n = 0; n < keys::kRoom; ++n) p.present.codes[n] = code();
    ref<uint32_t>(0x447080) = 1;
}
void with_file(Random& r, Call& c) { situation(r, c); c.r.eax = 0x7000; }
void typed(Random& r, Call& c) { situation(r, c); c.r.edx = r() % 4 ? trial::memory(4) : 0; c.r.ebx = r() % 4 ? trial::memory(4) : 0; }
void typed_heap(const Call& c, std::vector<Function::Output>& out) { heap(c, out); if (c.r.edx) out.push_back({c.r.edx, 1}); if (c.r.ebx) out.push_back({c.r.ebx, 1}); }
constexpr auto kProve = &trial::prove;
constexpr Function kFunctions[] = {
    // The thread that turned the events of the device into codes. Ours does that in read_keyboard.
    {.where = 0x40a3a0, .name = "keyboard thread", .run = [](Call& c) { c.r.eax = 0; }, .prologue = 6, .stack_arguments = 1, .callee_pops = true, .prove = &trial::pass_keyboard_thread, .shown_by = 0x40ac7c},
    // Goes with them: 0x40a8f0 0x40aba8
    {.where = 0x40ac7c, .name = "start the keyboard", .run = [](Call&) { start_keyboard(); }, .prologue = 8, .result = 0, .vary_call = situation, .variations = 300, .prove = &trial::prove_keyboard_start},
    {.where = 0x40ad50, .name = "end the keyboard", .run = [](Call&) { end_keyboard(); }, .prologue = 10, .result = 0, .vary_call = situation, .variations = 200, .prove = kProve},
    // Goes with them: 0x42dbd8
    {.where = 0x40add4, .name = "read the keyboard", .run = [](Call& c) { c.r.eax = read_keyboard(); }, .prologue = 5, .outputs = heap, .vary_call = situation, .variations = 6000, .prove = kProve},
    {.where = 0x40b2d8, .name = "begin a recording of keys", .run = [](Call& c) { begin_recording(c.r.eax); }, .prologue = 6, .result = 0, .vary_call = with_file, .variations = 200, .prove = kProve},
    {.where = 0x40b43c, .name = "end the recording of keys", .run = [](Call&) { end_recording(); }, .prologue = 7, .result = 0, .vary_call = situation, .variations = 200, .prove = kProve},
    {.where = 0x40b4c0, .name = "begin a replay of keys", .run = [](Call& c) { begin_replay(c.r.eax); }, .prologue = 6, .result = 0, .vary_call = with_file, .variations = 500, .prove = kProve},
    {.where = 0x40b668, .name = "end the replay of keys", .run = [](Call&) { end_replay(); }, .prologue = 7, .result = 0, .vary_call = situation, .variations = 100, .prove = kProve},
    {.where = 0x40b698, .name = "listen to typing", .run = [](Call& c) { c.r.eax = to_guest(add_listener(c.r.eax)); }, .prologue = 7, .outputs = heap,
     .vary_call = [](Random& r, Call& c) { situation(r, c); c.r.eax = 1 + r() % 20; }, .variations = 200, .prove = kProve},
    {.where = 0x40b6e4, .name = "stop listening to typing", .run = [](Call& c) { remove_listener(ptr<Listener>(c.r.eax)); }, .prologue = 7, .result = 0, .outputs = heap, .vary_call = situation, .variations = 200, .prove = kProve},
    {.where = 0x40b70c, .name = "has something been typed", .run = [](Call& c) { c.r.eax = has_typed(ref<Listener>(c.r.eax)); }, .prologue = 6, .vary_call = situation, .variations = 100, .prove = kProve},
    {.where = 0x40b71c, .name = "take what has been typed", .run = [](Call& c) { c.r.eax = take_typed(ref<Listener>(c.r.eax), ptr<char>(c.r.edx), ptr<uint8_t>(c.r.ebx)); }, .prologue = 6, .outputs = typed_heap, .vary_call = typed, .variations = 500, .prove = kProve},
};
} // namespace
Functions keyboard_functions() { return listed<kFunctions>(); }
} // namespace ijh::port::medium
