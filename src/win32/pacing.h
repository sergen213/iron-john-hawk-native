#pragma once
#include <cstdint>

namespace ijh::win32 {
uint32_t clock_ms();                                  // what timeGetTime counts
void sleep_until_ms(uint32_t due);                    // on that clock; returns early when the game is told to exit
using TimeHook = uint32_t (*)(uint32_t now);          // sees every timeGetTime call and returns its result
void set_time_hook(TimeHook);
} // namespace ijh::win32
