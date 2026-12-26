#pragma once
// How the media functions reach everything outside of them. During a comparison these calls are not made: they are checked against what the original has
// asked for, and get the same answers (media_trial.h).
#include <initializer_list>
#include <string_view>
#include "port/data.h"

namespace ijh::port::medium {
struct Registers {                        // that carry parameters
    uint32_t eax = 0, ecx = 0, edx = 0, ebx = 0, esi = 0;
    operator guest::Regs() const { guest::Regs r{}; r.eax = eax; r.ecx = ecx; r.edx = edx; r.ebx = ebx; r.esi = esi; return r; }
};
uint32_t call(addr function, const Registers& = {}, std::initializer_list<uint32_t> stack = {}); // of the game, wherever it is rewritten already
uint32_t imported(addr entry, std::initializer_list<uint32_t> arguments = {});                   // of a library; entry: in the program's import table

addr take_memory(uint32_t bytes);         // of the game, zeroed; 0: none left [0x40b898]
void give_back(addr& memory);             // and clears the address [0x40b8f8]
void give_up(std::string_view why);       // ends the program [0x406a7c]
} // namespace ijh::port::medium
