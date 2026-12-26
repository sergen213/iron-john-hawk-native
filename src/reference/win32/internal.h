#pragma once
#include "core/log.h"
#include "reference/runtime/program.h"
#include "reference/runtime/sync.h"
#include "host/host.h"
#include <atomic>

namespace ijh::win32 {
using namespace ijh::guest;
using log::Cat;

constexpr uint32_t kInvalidHandle = 0xffffffff;
constexpr const char* kGuestDir = "C:\\IronJohn";       // the merged view of installation and save folder
constexpr const char* kExeName = "ijwin.exe";

void register_kernel32();
void register_files();
void register_locale();
void register_user32();
void register_misc();        // ole32
void register_ddraw();
void register_dinput();
void register_miles();       // mss32
void register_smack();       // smackw32
addr create_direct_draw();

void install();               // registers every export; before the executable is loaded and after host::install
uint32_t now_ms();           // milliseconds since the program started, never zero
void post_message(uint32_t hwnd, uint32_t m, uint32_t w, uint32_t l); // any thread

#define IJH_EXPORT(dll, fn) export_symbol(dll, #fn, stdcall_thunk<fn>(#fn))
} // namespace ijh::win32
