#pragma once
// Comparison of functions that do more than change the program's data: scripts draw, play sounds, open files, take memory and start other scripts. Such a
// function cannot simply run twice. So both versions run as a rehearsal first, in which each effect on the outside is only written down and answered with an
// invented result. Both must ask for the same effects in the same order and leave the same data. Then the function runs once for real.
//
// The original rehearses in a copy of the program's code, made before anything is hooked. In the copy the functions with effects lead to the notebook.
#include <initializer_list>
#include "port/port.h"

namespace ijh::port::rehearsal {
void prepare();                           // copies the code; only for IJH_PORT=compare, before the first hook
bool comparing();                         // whether prepare() was called
bool active();                            // our own version rehearses on this thread: it reaches original functions through call()
uint32_t call(guest::addr function, const guest::Regs&, std::initializer_list<uint32_t> stack);
void check_on_the_way(const Function&);   // the original's rehearsal leads to the hooked version of this function, so that it is compared too

struct Subject { guest::addr where; guest::Handler run; uint8_t stack_arguments; uint32_t result; };
bool prove(const Subject&, guest::Call&, guest::addr original);
// Rehearses both versions from the present state and restores it. For made-up situations.
bool agree(const Subject&, const guest::Regs&, bool tell);         // tell: writes a difference to the log
// As Function::prove.
template <guest::addr Where, guest::Handler Run, uint32_t Result = ~0u, uint8_t StackArguments = 0>
bool proof(guest::Call& c, guest::addr original) { return prove({Where, Run, StackArguments, Result}, c, original); }
} // namespace ijh::port::rehearsal
