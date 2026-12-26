#pragma once
// Comparison of functions that do more than change the program's data: scripts draw, play sounds, open files, take memory and start other scripts. Such a
// function cannot simply run twice. So both versions run as a rehearsal first, in which each effect on the outside is only written down and answered with an
// invented result. Both must ask for the same effects in the same order and leave the same data. Then the function runs once for real.
//
// The original rehearses in a copy of the program's code, made before anything is hooked. In the copy the functions with effects lead to the notebook. Which
// functions these are depends on what is compared, so each table of effects has a copy of its own.
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include "port/port.h"

namespace ijh::port::rehearsal {
void prepare();                           // copies the code; only for IJH_PORT=compare, before the first hook
#ifdef IJH_REFERENCE
bool comparing();
#else
constexpr bool comparing() { return false; }
#endif
//                         // whether prepare() was called
#ifdef IJH_REFERENCE
bool active();
#else
constexpr bool active() { return false; }
#endif
//                            // our own version rehearses on this thread: it reaches original functions through call()
uint32_t call(guest::addr function, const guest::Regs&, std::initializer_list<uint32_t> stack);
void check_on_the_way(const Function&);   // the original's rehearsal leads to the hooked version of this function, so that it is compared too

// How a parameter of an effect is written down. An address of the caller's own variable means nothing, but its contents may.
enum class Read : uint8_t { No, Full, Half, Byte, Text, HalfAt, FullAt, Parameters };
enum class Answer : uint8_t { Nothing, Truth, Few, Level, Address, Memory };
enum class Gives : uint8_t { Nothing, NumberAtEdx, NumberAtEbx, NumberAtEax, PictureAtEdx, ZeroAtEax };
struct Effect {
    guest::addr where;
    const char* name;                     // "" if ours does without it: then it is not written down
    Read eax = Read::No, edx = Read::No, ebx = Read::No, ecx = Read::No;
    Answer answer = Answer::Nothing;
    Gives gives = Gives::Nothing;
    uint8_t stack = 0;                    // 16-bit or 32-bit parameters on the stack, which the function removes
    uint32_t wide = 0;                    // bit set of those with 32 bits
    uint32_t (*invent)(const guest::Regs&, uint32_t chance) = nullptr;          // makes up the result and what else the function changes
};
struct Table;                             // effects and the copy of the code that leads to them
// Of two effects with the same address the later one counts. The effects must live as long as the program. Null unless comparing().
const Table* make_table(std::initializer_list<std::span<const Effect>>);
std::span<const Effect> script_effects();
// For effects without an address, such as calls of the operating system: writes one down while either version rehearses, and gives a random number that is
// the same for both. Nothing if there is no rehearsal on this thread.
std::optional<uint32_t> note(const std::string&);
bool silent();                            // the original rehearses; for effects that ours does without
#ifdef IJH_REFERENCE
guest::addr in_rehearsal(const Table&, guest::addr function);                  // where the rehearsing original has it; for tables of functions in the data
#else
// The finished program does not compare; without optimization the compiler keeps calls of these all the same.
inline guest::addr in_rehearsal(const Table&, guest::addr) { return 0; }
#endif

struct Subject {
    guest::addr where; guest::Handler run; uint8_t stack_arguments; uint32_t result;
    void (*outputs)(const guest::Regs&, std::vector<Function::Output>&) = nullptr;        // as in Function
    const Table* effects = nullptr;       // those of the scripts if null
};
#ifdef IJH_REFERENCE
bool prove(const Subject&, guest::Call&, guest::addr original);
#else
inline bool prove(const Subject&, guest::Call&, guest::addr) { return true; }
#endif
// Rehearses both versions from the present state and restores it. For made-up situations.
#ifdef IJH_REFERENCE
bool agree(const Subject&, const guest::Regs&, bool tell);         // tell: writes a difference to the log
#else
inline bool agree(const Subject&, const guest::Regs&, bool) { return true; }
#endif
// As Function::prove.
template <guest::addr Where, guest::Handler Run, uint32_t Result = ~0u, uint8_t StackArguments = 0>
bool proof(guest::Call& c, guest::addr original) { return prove({Where, Run, StackArguments, Result}, c, original); }
} // namespace ijh::port::rehearsal
