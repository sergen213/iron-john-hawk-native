#pragma once
// The game's memory, and calls of its functions by address.
//
// The game keeps its data where the original had it, below 4 GiB, so that addresses in it and in saved games fit into 32 bits. A function is called by the
// address that it had in the original; what runs is our own (direct.cpp). The reference build (src/reference) has another version of this interface: it maps the
// user's IJWIN.EXE, runs it in a 32-bit code segment and puts our functions in front of the original's, to compare them.
//
// Handlers run on the game's thread. They must not touch SDL video or the Canvas (main thread only): that is what src/host/host.h is for.
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>

namespace ijh::guest {
using addr = uint32_t;

// ---- memory ---------------------------------------------------------------------------------------
template <class T = void> T* ptr(addr a) { return reinterpret_cast<T*>(uintptr_t(a)); }          // 0 -> nullptr
inline addr to_guest(const void* p) { return addr(reinterpret_cast<uintptr_t>(p)); }             // p must be guest memory
template <class T> T& ref(addr a) { return *ptr<T>(a); }

bool init_memory();                                   // reserves the guest address range; call it first in main(), before graphics drivers load
addr alloc(size_t bytes, bool zero = true);           // general heap, 16-byte aligned; 0 when exhausted
addr realloc(addr, size_t bytes, bool zero = true);
void free(addr);
size_t alloc_size(addr);
addr alloc_pages(size_t bytes, bool executable = false, addr wanted = 0); // page granular, zeroed
void free_pages(addr, size_t bytes);
addr strdup(std::string_view);                        // NUL-terminated copy on the guest heap

// Guest pointer with the guest's 4-byte layout, for use inside packed guest structs.
template <class T> struct Ptr {
    addr value = 0;
    T* get() const { return ptr<T>(value); }
    T* operator->() const { return get(); }
    T& operator*() const { return *get(); }
    explicit operator bool() const { return value != 0; }
};
static_assert(sizeof(Ptr<int>) == 4);

// ---- calls out of the guest --------------------------------------------------------------------------
// Register state at the moment of the call. eax/edx are the return value. args points at the first stack argument.
struct Regs { uint32_t eax, ecx, edx, ebx, esi, edi, ebp, esp, eflags, eip; };
struct Call { Regs& r; uint32_t* args; const char* name; };
using Handler = void (*)(Call&);

// Creates guest-callable code that runs the handler and then returns, popping arg_bytes (0 for cdecl).
addr make_thunk(const char* name, Handler, uint32_t arg_bytes);

namespace detail {
template <class T> constexpr uint32_t slots = std::is_pointer_v<T> || sizeof(T) <= 4 ? 1 : 2;
template <class T> T take(const uint32_t*& a) {
    if constexpr (std::is_pointer_v<T>) return reinterpret_cast<T>(uintptr_t(*a++));
    else { T v{}; std::memcpy(&v, a, sizeof(T)); a += slots<T>; return v; }
}
template <class R> void give(Regs& r, R v) {
    if constexpr (std::is_pointer_v<R>) r.eax = to_guest(v);
    else if constexpr (sizeof(R) == 8) { const uint64_t w = uint64_t(v); r.eax = uint32_t(w); r.edx = uint32_t(w >> 32); }
    else r.eax = uint32_t(v);
}
template <auto Fn> struct Bind;
template <class R, class... A, R (*Fn)(A...)> struct Bind<Fn> {
    static constexpr uint32_t bytes = 4 * (0 + ... + slots<A>);
    static void run(Call& c) {
        [[maybe_unused]] const uint32_t* a = c.args;
        // Braced init guarantees left-to-right evaluation of take().
        struct Pack { std::tuple<A...> t; } p{std::tuple<A...>{take<A>(a)...}};
        if constexpr (std::is_void_v<R>) std::apply(Fn, p.t);
        else give<R>(c.r, std::apply(Fn, p.t));
    }
};
} // namespace detail

// Binds a native function whose parameters mirror the 32-bit prototype: use uint32_t/int32_t, float/double,
// 64-bit integers, or raw pointers (which receive guest addresses). size_t, long and HANDLE-as-pointer are wrong here.
template <auto Fn> addr stdcall_thunk(const char* name) { return make_thunk(name, &detail::Bind<Fn>::run, detail::Bind<Fn>::bytes); }
template <auto Fn> addr cdecl_thunk(const char* name) { return make_thunk(name, &detail::Bind<Fn>::run, 0); }

// ---- calls into the guest ---------------------------------------------------------------------------
// Only valid on the game's threads.
uint32_t call(addr fn, std::initializer_list<uint32_t> args = {});
uint32_t thiscall(addr fn, uint32_t ecx, std::initializer_list<uint32_t> args = {});
// Watcom's register convention: eax, edx, ebx and ecx as in the given state, plus stack arguments. Returns eax.
uint32_t call_with(addr fn, const Regs&, std::initializer_list<uint32_t> args = {});

// ---- functions ----------------------------------------------------------------------------------------
// Replaces a guest function. The handler sees the original entry state (ecx for thiscall; args[0] is the first stack
// argument) and must know the callee's own stack cleanup. Returns an address that runs what stood there before; 0 if nothing did.
// Hooking the same function again chains: the newest handler runs first. prologue_bytes: whole instructions covering at least 5 bytes. Relative jumps and calls among them
// are adapted; 0 and an error in the log if they lead into these bytes. Nothing in the rest of the function may jump there either, which is not checked.
addr hook(addr function, const char* name, Handler, uint32_t arg_bytes, uint32_t prologue_bytes);

// ---- calls by address -------------------------------------------------------------------------------
// In the finished program an address of the original is only the name of the function that has taken its place.
addr set_function(addr where, const char* name, Handler); // before the start; returns what stood there before, or 0. The reference build has hook() for that
bool start_function(addr where, std::string& error);      // on the game's thread; at once
void leave_if_ended();                                  // ends the game's thread if the program is to end; loops that wait must call it

void request_exit(uint32_t code);                       // guest ExitProcess, or the host asking to stop
bool on_guest_thread();                                 // the game's own
[[noreturn]] void exit_thread(uint32_t code);
bool has_exited(uint32_t* code = nullptr);
bool crashed();                                         // the exit was caused by a fault; details are in the log
// Called once on the faulting thread after the report was logged.
void set_crash_hook(void (*)(const char* report));
std::string describe(addr code);                        // "ijh+0x1234" style location
} // namespace ijh::guest
