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
#include <optional>
#include "port/port.h"

namespace ijh::port::trial {
bool prove(guest::Call&, guest::addr original); // as Function::prove; also for functions that call each other
bool pass(guest::Call&, guest::addr original);  // for functions that another comparison shows: only runs the original
bool prove_keyboard_start(guest::Call&, guest::addr original); // also compares the keyboard thread and all invented situations
bool prove_clock_start(guest::Call&, guest::addr original);    // also compares what happens at each tick
bool pass_keyboard_thread(guest::Call&, guest::addr original);

bool on_paper();                                 // our version runs only for comparison
std::array<uint8_t, 256> held_keys();            // that the original has found then
guest::addr memory(uint32_t bytes);              // zeroed, for the length of an invented situation
} // namespace ijh::port::trial
