#pragma once
// Files by the addresses of their functions (resources_open.cpp), so that a comparison sees what is done with them.
#include "port/script_engine.h"

namespace ijh::port::screen::file {
constexpr uint32_t kFromStart = 0;
inline addr open(addr name, addr mode) { return engine::call(0x418750, {.eax = name, .edx = mode}); }
inline void close(addr f) { engine::call(0x418b8c, {.eax = f}); }
inline void seek(addr f, uint32_t to) { engine::call(0x418c00, {.eax = f, .edx = to, .ebx = kFromStart}); }
inline uint32_t tell(addr f) { return engine::call(0x418c58, {.eax = f}); }
inline bool at_end(addr f) { return engine::call(0x418e48, {.eax = f}) != 0; }
inline char get(addr f) { return char(engine::call(0x418d24, {.eax = f})); }
inline bool read(addr f, addr to, uint32_t bytes) { return engine::call(0x418c78, {.eax = to, .ecx = f, .edx = bytes, .ebx = 1}) == 1; }
inline bool write(addr f, addr from, uint32_t bytes) { return engine::call(0x418d08, {.eax = from, .ecx = f, .edx = bytes, .ebx = 1}) == 1; }
template <class T> bool read(addr f, T& to) {
    const engine::Shared<T> v;
    const bool good = read(f, v.at(), sizeof(T));
    to = *v;
    return good;
}
template <class T> bool write(addr f, const T& from) { const engine::Shared<T> v(from); return write(f, v.at(), sizeof(T)); }
} // namespace ijh::port::screen::file
