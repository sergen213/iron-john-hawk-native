#pragma once
// Made-up situations for the comparison of levels*.cpp; see `vary` and `probe` in port.h.
#include <random>
#include "port/resources.h"

namespace ijh::port::level::trial {
#ifdef IJH_REFERENCE
void add_what_scripts_change(resource::Outputs&);    // outside of the program's data: random numbers, the lists of sounds and of pictures
void add_types(resource::Outputs&);                  // of objects, with their animations
#else
// The finished program does not compare; without optimization the compiler keeps calls of these all the same.
inline void add_what_scripts_change(resource::Outputs&) {}
inline void add_types(resource::Outputs&) {}
#endif
void vary_area_file(std::mt19937&, guest::Regs&);
void vary_map(std::mt19937&, guest::Regs&);
void vary_module(std::mt19937&, guest::Regs&);
void vary_state_to_write(std::mt19937&, guest::Regs&);
void vary_state_to_read(std::mt19937&, guest::Regs&);
void vary_game_to_save(std::mt19937&, guest::Regs&);
void vary_game_to_load(std::mt19937&, guest::Regs&);
void vary_list(std::mt19937&, guest::Regs&);
void vary_step(std::mt19937&, guest::Regs&);
void vary_dialog(std::mt19937&, guest::Regs&);
void vary_end(std::mt19937&, guest::Regs&);
void use_folders(std::mt19937&, guest::Regs&);       // calls all functions of levels_folders.cpp
void read_invented_texts(std::mt19937&, guest::Regs&);   // calls all functions that read a level's description, as text and compiled
} // namespace ijh::port::level::trial
