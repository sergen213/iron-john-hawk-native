#pragma once
// What scripts ask of parts of the program that are not rewritten yet.
#include <initializer_list>
#include <string_view>
#include "port/data.h"
#include "port/script_rehearsal.h"

namespace ijh::port::engine {
struct Registers {                        // that carry parameters
    uint32_t eax = 0, ecx = 0, edx = 0, ebx = 0;
    operator guest::Regs() const { guest::Regs r{}; r.eax = eax; r.ecx = ecx; r.edx = edx; r.ebx = ebx; return r; }
};
inline uint32_t call(addr function, const Registers& r = {}, std::initializer_list<uint32_t> stack = {}) {
    if constexpr (kReference) if (rehearsal::active()) return rehearsal::call(function, r, stack);
    return guest::call_with(function, r, stack);
}

// A block of guest memory for the length of a scope, for functions that take an address.
class Scratch {
public:
    explicit Scratch(uint32_t bytes);
    ~Scratch();
    Scratch(const Scratch&) = delete;
    Scratch& operator=(const Scratch&) = delete;
    addr at() const { return at_; }
private:
    addr at_;
    uint32_t bytes_;
};
template <class T> class Shared {
public:
    explicit Shared(const T& v = {}) : block_(sizeof(T)) { ref<T>(block_.at()) = v; }
    addr at() const { return block_.at(); }
    T& operator*() const { return ref<T>(at()); }
    T* operator->() const { return ptr<T>(at()); }
private:
    Scratch block_;
};

inline addr take_memory(uint32_t bytes) { return call(0x40b898, {.eax = bytes}); }
inline void give_back(addr memory) { const Shared<addr> at(memory); call(0x40b8f8, {.eax = at.at()}); }
void message(std::string_view);           // a text of a script, for the program's log
void remark(std::string_view);            // our own words, without %
void give_up(std::string_view);           // shows our own words and ends the program

// Pixels of the screen. A color has 5, 6 and 5 bits or as the screen wants it; the parts are given as numbers up to 31.
inline uint16_t color(int red, int green, int blue) { const PixelFormat f = screen_format(); return uint16_t(red << f.red | green << f.green | blue << f.blue); }
inline void draw_line(int x0, int y0, int x1, int y1, uint16_t color) { call(0x42fd48, {.eax = uint32_t(x0), .ecx = uint32_t(y1), .edx = uint32_t(y0), .ebx = uint32_t(x1)}, {color}); }
inline void draw_box(int x, int y, int w, int h, uint16_t color) { call(0x42fea0, {.eax = uint32_t(x), .ecx = uint32_t(h), .edx = uint32_t(y), .ebx = uint32_t(w)}, {color}); }
inline void draw_picture(int x, int y, addr picture) { call(0x42fe80, {.eax = uint32_t(x), .edx = uint32_t(y), .ebx = picture}); }
inline addr font(int n) { return ref<addr>(0x50eae0 + addr(n) * 4); }
inline int text_width(addr text, addr font) { return int(call(0x42fbd4, {.eax = text, .edx = font})); }
inline void draw_text(int x, int y, addr text, addr font) { call(0x42fc0c, {.eax = uint32_t(x), .ecx = font, .edx = uint32_t(y), .ebx = text}); }

inline bool has_sound() { return ref<uint32_t>(0x446ef8); }
class Sound {                             // held in memory while something is done with it
public:
    explicit Sound(uint16_t number) : number_(number), at_(call(0x426970, {.eax = number})) {}
    ~Sound() { call(0x426990, {.eax = number_}); }
    Sound(const Sound&) = delete;
    Sound& operator=(const Sound&) = delete;
    enum Status { Stopped = 2 };
    void play() const { call(0x426dfc, {.eax = at_}); }
    void repeat(int times) const { call(0x4271c8, {.eax = at_, .edx = uint32_t(times)}); }
    void stop() const { call(0x42737c, {.eax = at_}); }
    int status() const { return int(call(0x4273c8, {.eax = at_})); }
    void set_volume(double v) const { call(0x4273f8, {.eax = at_, .edx = uint8_t(int(v))}); }
    int volume() const { return uint8_t(call(0x427464, {.eax = at_})); }
private:
    uint32_t number_;
    addr at_;
};
} // namespace ijh::port::engine
