#pragma once
// What functions do besides changing the program's data: memory they allocate and free, files they open, write and remove.
// To compare two versions of such a function, both must begin with the same heap and the same files. So while our version
// runs, everything is written down and taken back afterwards; the original then gets the same blocks at the same addresses,
// and at the end both have to have done the same, with the same contents. Outside of comparisons nothing is written down.
#include <cstdint>
#include <functional>
#include <string>
#include "runtime/guest.h"

namespace ijh::port::journal {
void install();                           // for comparisons: lets the allocations of original code through here too

#ifdef IJH_REFERENCE
guest::addr allocate(uint32_t bytes);     // zeroed; 0 when there is no memory left
void release(guest::addr block, void (*really)(guest::addr) = guest::free);
bool dry();                               // what is done now is taken back later, so nothing may leave this process
void note(std::string what);              // done to a file; compared as text
void undo_later(std::function<void()>);
#else
inline guest::addr allocate(uint32_t bytes) { return guest::alloc(bytes); }
inline void release(guest::addr block, void (*really)(guest::addr) = guest::free) { really(block); }
constexpr bool dry() { return false; }
inline void note(const std::string&) {}
inline void undo_later(const std::function<void()>&) {}
#endif

// For port.cpp, in this order.
void begin_ours();
void take_back();
std::string judge();                      // after the original has run: what it did differently; empty if nothing
bool released(guest::addr block);         // by the original that has just run
// Around a comparison in a made-up situation: afterwards the original's effects are taken back too.
void begin_trial();
void end_trial();
} // namespace ijh::port::journal
