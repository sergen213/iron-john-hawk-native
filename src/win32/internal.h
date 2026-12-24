#pragma once
#include "core/log.h"
#include "runtime/guest.h"
#include "runtime/sync.h"
#include "win32/host.h"
#include <atomic>

namespace ijh::audio { class Mixer; }
namespace ijh::win32 {
using namespace ijh::guest;
using log::Cat;
extern Options g_options;
extern Host* g_host;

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
audio::Mixer& mixer();
void shutdown_audio();
extern std::atomic<bool> g_clock_held;

uint32_t now_ms();           // milliseconds since the program started, never zero
void post_message(uint32_t hwnd, uint32_t m, uint32_t w, uint32_t l); // any thread

#define IJH_EXPORT(dll, fn) export_symbol(dll, #fn, stdcall_thunk<fn>(#fn))
} // namespace ijh::win32
