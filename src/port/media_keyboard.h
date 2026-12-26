#pragma once
// Between the parts of the keyboard: how changes of keys become codes, as the original's keyboard thread did it. One code for each change: that of
// the key, plus 0x80 when it is let go, and 0xe0 before it for an extended key.
#include <array>
#include <cstdint>
#include "port/media_platform.h"
#include "port/script_engine.h"

namespace ijh::port::medium {
inline uint8_t* key_states() { return ptr<uint8_t>(0x468dd0); } // bit 0: the normal key of this code is down, bit 1: the extended one
void handle_window_messages();            // [0x42dbd8]

namespace keys {
uint16_t& queue_size();
uint8_t* queue();                         // codes that read_keyboard has not used yet
uint8_t* held();                          // as key_states, but up to date with the queue
void change(platform::Key);
void catch_up(const std::array<uint8_t, 256>& down); // after the device was lost: whatever has changed meanwhile
} // namespace keys
} // namespace ijh::port::medium
