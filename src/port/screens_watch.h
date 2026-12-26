#pragma once
// Calls of DirectDraw and DirectInput. While a comparison rehearses (script_rehearsal.h), those of both versions are written down and answered with invented
// results; otherwise they are carried out.
#include <initializer_list>
#include "runtime/guest.h"

namespace ijh::port::watch {
enum class Method { MakeSurface, OtherVersion, Release, CopyFast, Flip, Lock, Unlock, MouseState };
uint32_t call(Method, std::initializer_list<uint32_t> arguments);  // the first one is the object
void begin();                             // for comparisons, before the original rehearses: sees its calls from now on
} // namespace ijh::port::watch
