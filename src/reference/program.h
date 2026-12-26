#pragma once
#include "runtime/guest.h"

namespace ijh::reference { void widen_original(int width, guest::addr game_width); }              // widen.cpp
namespace ijh::port::files { void install_in_original(); }     // port/library_files.cpp
