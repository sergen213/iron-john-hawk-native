#pragma once
// What only the reference build can do: map the user's original 32-bit program at its preferred base inside this 64-bit process and let the CPU run it through a
// 32-bit code segment. Every operating-system service that it imports is a "thunk" that switches back to 64-bit code and calls a native C++ function.
#include "runtime/guest.h"

namespace ijh::guest {
// ---- imports ----------------------------------------------------------------------------------------
// Modules register exports by DLL name (case-insensitive, without ".dll") before the image is loaded.
void export_symbol(std::string_view dll, std::string_view name, addr thunk);
void export_ordinal(std::string_view dll, uint32_t ordinal, addr thunk);
addr find_export(std::string_view dll, std::string_view name); // 0 when unknown
bool has_module(std::string_view dll);

// ---- COM --------------------------------------------------------------------------------------------
// A guest object whose first word points at a shared vtable built from thunks. Host state hangs off `host`.
struct ComObject { addr vtable; uint32_t refs; uint64_t host; };
static_assert(sizeof(ComObject) == 16);
addr make_vtable(std::span<const addr> methods);
addr make_com_object(addr vtable, void* host);        // refs = 1
template <class T> T* host_of(addr object) { return reinterpret_cast<T*>(ref<ComObject>(object).host); }

// ---- threads ----------------------------------------------------------------------------------------
struct Thread;                                          // one per guest thread
uint32_t create_thread(addr entry, addr param, uint32_t stack_bytes, bool suspended, uint32_t* id); // returns a handle
uint32_t current_thread_id();
uint32_t last_error();
void set_last_error(uint32_t);
bool on_guest_thread();
struct Bounds { addr low, high; };
Bounds stack_bounds();                                  // of the calling guest thread
addr caller_address();                                  // return address of the host call being handled; 0 off guest threads
[[noreturn]] void exit_thread(uint32_t code);

// ---- image --------- --------------------------------------------------------------------------------
struct Module { std::string name; std::filesystem::path path; addr base = 0, preferred = 0; uint32_t size = 0; addr entry = 0; };
// Maps a PE32 file. The main module must land on its preferred base; DLLs are relocated when necessary.
std::optional<Module> load_module(const std::filesystem::path&, bool is_dll, std::string& error);
const Module* find_module(std::string_view name);
const Module* module_at(addr inside);
addr module_export(const Module&, std::string_view name, uint32_t ordinal = 0);

void patch(addr where, std::span<const uint8_t> expected, std::span<const uint8_t> bytes); // verifies, then writes code

// Starts the main module's entry point (after the DLLs' DllMain) on a new guest thread and returns at once.
bool start_main(const Module&, uint32_t stack_bytes, std::string& error);
} // namespace ijh::guest
