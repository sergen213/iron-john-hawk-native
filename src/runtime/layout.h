#pragma once
// Where things lie below 4 GiB.
#include "runtime/guest.h"

namespace ijh::guest {
constexpr addr kImageBase = 0x00400000;                          // up to kCodeBase: the program's data at the addresses of the original, and in the reference build its code
constexpr addr kCodeBase = 0x08000000, kCodeSize = 0x02000000;   // thunks: code in the reference build, else only numbers
constexpr addr kArenaBase = 0x10000000, kArenaEnd = 0x7f000000;  // heap, and in the reference build stacks and DLLs
constexpr addr kDllEnd = 0x11000000;                             // [kArenaBase, kDllEnd) is only given out on request: DLLs prefer 0x10000000
} // namespace ijh::guest
