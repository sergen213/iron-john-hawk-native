#pragma once
#include <random>

// Calls functions of this subsystem in situations that play does not reach; see port.h, `vary`.
namespace ijh::port::resource {
void rehearse_files(std::mt19937&);       // when a level begins
void rehearse_pictures(std::mt19937&);
void rehearse_animations(std::mt19937&);
void rehearse_cache(std::mt19937&);       // when the map has its pictures
} // namespace ijh::port::resource
