#pragma once
// Comparison of the media functions. Most of what they do is to ask for something outside: play this, wait for that, read a file. So the original runs first,
// really, and everything it asks for is written down with the answers. Then the state from before comes back and our version runs on paper: it must ask for the same
// things in the same order, gets the same answers, and must leave the same data. The state that the original has left stays.
//
// Functions with `vary_call` are also compared in invented situations, in which nothing is asked for real and the answers are invented too. That is done
// once, before the program starts its keyboard thread.
//
// Left out: messages for the log, and the objects of Windows by which the original's threads share the devices. Our version has neither.
#include <array>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include "port/port.h"

namespace ijh::port::trial {
#ifdef IJH_REFERENCE
bool prove(guest::Call&, guest::addr original); // as Function::prove; also for functions that call each other
guest::addr memory(uint32_t bytes);              // zeroed, for the length of an invented situation
#else
// The finished program does not compare; without optimization the compiler keeps calls of these all the same.
inline bool prove(guest::Call&, guest::addr) { return true; }
inline guest::addr memory(uint32_t) { return 0; }
#endif
bool pass(guest::Call&, guest::addr original);  // for functions that another comparison shows: only runs the original
bool prove_keyboard_start(guest::Call&, guest::addr original); // also compares the keyboard thread and all invented situations
bool prove_clock_start(guest::Call&, guest::addr original);    // also compares what happens at each tick
bool pass_keyboard_thread(guest::Call&, guest::addr original);

#ifdef IJH_REFERENCE
bool on_paper();                                 // our version runs only for comparison
#else
constexpr bool on_paper() { return false; }
#endif
uint32_t ask(guest::addr function, const guest::Regs&, std::initializer_list<uint32_t> stack);    // on paper: checks what is asked for and answers as the original's was
uint32_t ask_library(guest::addr entry, std::initializer_list<uint32_t> arguments);
std::array<uint8_t, 256> held_keys();            // that the original has found then
} // namespace ijh::port::trial
