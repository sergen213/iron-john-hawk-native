#pragma once
// The game rewritten as native source, one function of the original at a time, until none of the original is left
// (docs/port-status.md). A rewritten function takes the place of the original one in the running game. For the proof both
// run from the same state, and everything the program can write is compared afterwards.
#include <cstdint>
#include <random>
#include <span>
#include <string>
#include <vector>
#include "runtime/guest.h"

namespace ijh::port {
struct Function {
    guest::addr where;                    // of the original
    const char* name;
    guest::Handler run;                   // takes registers and stack arguments as the original does, and leaves its result
    uint8_t prologue;                     // whole instructions, at least 5 bytes, without relative jumps
    uint8_t stack_arguments = 0;          // of 4 bytes
    bool callee_pops = false;
    uint32_t result = ~0u;                // the bits of eax that callers may use; 0: none
    // Memory outside the program's data that the function writes, usually on its caller's stack.
    struct Output { guest::addr where = 0; uint32_t bytes = 0; };
    Output (*output)(const guest::Call&) = nullptr;
    // Changes the state and the registers to another valid situation, so that branches are compared which play rarely reaches.
    void (*vary)(std::mt19937&, guest::Regs&) = nullptr;
    int variations = 5000;
};
// One list per subsystem.
std::span<const Function> camera();
std::span<const Function> collision();
std::span<const Function> light();
std::span<const Function> physics();

enum class Mode { Original, Native, Compare };
Mode mode_from_environment();             // IJH_PORT = original, native (default) or compare
void install(Mode);                       // after the program is mapped and before it starts, ahead of all other hooks

struct Result { std::string name; guest::addr where; uint64_t calls, compared, different; };
std::vector<Result> results();            // any thread
} // namespace ijh::port
