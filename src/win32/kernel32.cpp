#include "win32/internal.h"
#include "win32/pacing.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <ctime>
#include <fstream>
#include <linux/futex.h>
#include <filesystem>
#include <map>
#include <mutex>
#include <strings.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace ijh::win32 {
Options g_options;
Host* g_host = nullptr;

namespace {
int64_t monotonic_ns() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1'000'000'000LL + t.tv_nsec; }
const int64_t g_epoch = monotonic_ns();

// ---- process and environment --------------------------------------------------------------------------
uint32_t GetVersion() { return 0x08930005; }                    // Windows 2000: the CRT then uses HeapAlloc directly
uint32_t GetVersionExA(uint32_t* v) { v[1] = 5; v[2] = 0; v[3] = 2195; v[4] = 2; ptr<char>(to_guest(v + 5))[0] = 0; return 1; }
std::string command_line() { return std::format("\"{}\\{}\"{}{}", kGuestDir, kExeName, g_options.arguments.empty() ? "" : " ", g_options.arguments); }
addr wide(std::string_view s) { const addr a = alloc((s.size() + 1) * 2); for (size_t i = 0; i < s.size(); ++i) ptr<uint16_t>(a)[i] = uint8_t(s[i]); return a; }
addr GetCommandLineA() { static const addr a = guest::strdup(command_line()); return a; }
addr GetCommandLineW() { static const addr a = wide(command_line()); return a; }
void GetStartupInfoA(uint32_t* s) { std::memset(s, 0, 68); s[0] = 68; }
uint32_t GetModuleHandleA(const char* name) {
    if (!name) return find_module("")->base;
    if (const Module* m = find_module(name)) return m->base;
    if (!has_module(name)) { set_last_error(126); return 0; }
    // System modules have no image; the handle only needs to be stable and to work with GetProcAddress.
    static std::mutex mutex;
    static std::map<std::string, addr, std::less<>> fake;
    std::lock_guard l(mutex);
    auto [it, fresh] = fake.try_emplace(name, 0);
    if (fresh) it->second = guest::strdup(name);
    return it->second;
}
uint32_t LoadLibraryA(const char* name) { return GetModuleHandleA(name); }
uint32_t FreeLibrary(uint32_t) { return 1; }
uint32_t GetProcAddress(uint32_t module, const char* name) {
    const uint32_t key = to_guest(name);
    if (const Module* m = module_at(module)) return key < 0x10000 ? module_export(*m, "", key) : module_export(*m, name);
    const addr f = key < 0x10000 ? find_export(ptr<char>(module), "#" + std::to_string(key)) : find_export(ptr<char>(module), name);
    if (!f) set_last_error(127);
    return f;
}
uint32_t GetModuleFileNameA(uint32_t module, char* out, uint32_t size) {
    const Module* m = module ? module_at(module) : nullptr;
    const std::string s = std::format("{}\\{}", kGuestDir, m && m != find_module("") ? m->path.filename().string() : kExeName);
    if (!size) return 0;
    const uint32_t n = std::min<uint32_t>(uint32_t(s.size()), size - 1);
    std::memcpy(out, s.data(), n); out[n] = 0;
    return n;
}
uint32_t GetModuleFileNameW(uint32_t, uint16_t* out, uint32_t size) {
    const std::string s = std::format("{}\\{}", kGuestDir, kExeName);
    if (!size) return 0;
    const uint32_t n = std::min<uint32_t>(uint32_t(s.size()), size - 1);
    for (uint32_t i = 0; i < n; ++i) out[i] = uint8_t(s[i]);
    out[n] = 0;
    return n;
}
addr GetEnvironmentStrings() { return alloc(4); }
addr GetEnvironmentStringsW() { return alloc(4); }
uint32_t FreeEnvironmentStringsA(uint32_t a) { guest::free(a); return 1; }
uint32_t FreeEnvironmentStringsW(uint32_t a) { guest::free(a); return 1; }
uint32_t GetEnvironmentVariableA(const char*, char* out, uint32_t n) { if (n) out[0] = 0; set_last_error(203); return 0; }
uint32_t SetEnvironmentVariableA(const char*, const char*) { return 1; }
uint32_t SetEnvironmentVariableW(const uint16_t*, const uint16_t*) { return 1; }
uint32_t SetConsoleCtrlHandler(uint32_t, uint32_t) { return 1; }
uint32_t GetConsoleMode(uint32_t, uint32_t*) { set_last_error(6); return 0; }  // there is no console
uint32_t SetConsoleMode(uint32_t, uint32_t) { return 0; }
uint32_t ReadConsoleInputA(uint32_t, uint32_t, uint32_t, uint32_t* n) { if (n) *n = 0; return 0; }
uint32_t WriteConsoleA(uint32_t, const char* s, uint32_t n, uint32_t* done, uint32_t) { log::info(Cat::Compat, "console: {}", std::string_view(s, n)); if (done) *done = n; return 1; }
uint32_t SetProcessWorkingSetSize(uint32_t, uint32_t, uint32_t) { return 1; }
addr lstrcpyA(char* to, const char* from) { std::strcpy(to, from); return to_guest(to); }
uint32_t lstrlenA(const char* s) { return s ? uint32_t(std::strlen(s)) : 0; }
uint32_t GetCurrentProcess() { return 0xffffffff; }
uint32_t GetCurrentThread() { return 0xfffffffe; }
uint32_t GetCurrentProcessId() { return uint32_t(getpid()); }
uint32_t GetCurrentThreadId() { return current_thread_id(); }
void ExitProcess(uint32_t code) { request_exit(code); exit_thread(code); }
uint32_t TerminateProcess(uint32_t, uint32_t code) { ExitProcess(code); return 1; }
uint32_t GetLastError() { return last_error(); }
void SetLastError(uint32_t e) { set_last_error(e); }
uint32_t SetErrorMode(uint32_t) { return 0; }
uint32_t SetUnhandledExceptionFilter(uint32_t) { return 0; }
uint32_t UnhandledExceptionFilter(uint32_t) { return 1; }
uint32_t IsBadPtr(uint32_t p, uint32_t) { return p < 0x10000 || p >= 0x7fff0000; }
uint32_t IsBadCodePtr(uint32_t p) { return IsBadPtr(p, 1); }
void GlobalMemoryStatus(uint32_t* m) {
    // Fixed plausible values: the original treats sizes as signed 32-bit numbers.
    constexpr uint32_t MiB = 1u << 20;
    const uint32_t v[8] = {32, 25, 512 * MiB, 384 * MiB, 1024 * MiB, 896 * MiB, 0x7ffe0000, 0x70000000};
    std::memcpy(m, v, sizeof v);
}
uint32_t IsProcessorFeaturePresent(uint32_t f) { return f == 3 /* MMX */ || f == 8 /* RDTSC */; }

// ---- memory ---------------------------------------------------------------------------------------------
uint32_t HeapCreate(uint32_t, uint32_t, uint32_t) { return 0x00a70000; }
uint32_t HeapDestroy(uint32_t) { return 1; }
addr HeapAlloc(uint32_t, uint32_t flags, uint32_t n) { return alloc(n, flags & 8); }
addr HeapReAlloc(uint32_t, uint32_t flags, addr p, uint32_t n) {
    if (flags & 0x10) { const size_t have = alloc_size(p); if (have == size_t(-1) || n > have) return 0; }
    return guest::realloc(p, n, flags & 8);
}
uint32_t HeapFree(uint32_t, uint32_t, addr p) { guest::free(p); return 1; }
uint32_t HeapSize(uint32_t, uint32_t, addr p) { return uint32_t(alloc_size(p)); }
std::mutex g_pages_mutex;
std::map<addr, uint32_t> g_pages;                               // the C library's heap returns its segments, so sizes must be known
addr VirtualAlloc(addr where, uint32_t n, uint32_t type, uint32_t protect) {
    std::lock_guard l(g_pages_mutex);
    if (where && !(type & 0x2000)) return where;                // commit inside a reservation: already usable
    const addr a = alloc_pages(n, protect & 0xf0, where & ~0xffffu);
    if (a) g_pages[a] = n;
    return a;
}
uint32_t VirtualFree(addr a, uint32_t, uint32_t type) {
    if (type != 0x8000) return 1;                               // decommit: keep the pages
    std::lock_guard l(g_pages_mutex);
    const auto it = g_pages.find(a);
    if (it == g_pages.end()) { set_last_error(487); return 0; }
    free_pages(a, it->second);
    g_pages.erase(it);
    return 1;
}
// The C library (0x439777) asks for the bounds of its own stack.
uint32_t VirtualQuery(addr a, uint32_t* info, uint32_t size) {
    if (size < 28) return 0;
    const addr page = a & ~0xfffu;
    addr base = page, end = page + 0x1000;
    if (const auto [low, high] = stack_bounds(); a >= low && a < high) { base = low; end = high; }
    else {
        std::lock_guard l(g_pages_mutex);
        if (auto it = g_pages.upper_bound(a); it != g_pages.begin() && (--it, a < it->first + it->second)) { base = it->first; end = it->first + ((it->second + 0xfff) & ~0xfffu); }
    }
    const uint32_t v[7] = {page, base, 4, end - page, 0x1000, 4, 0x20000};
    std::memcpy(info, v, sizeof v);
    return 28;
}

// ---- threads and synchronisation -----------------------------------------------------------------------
uint32_t CreateThread(uint32_t, uint32_t stack, addr entry, addr param, uint32_t flags, uint32_t* id) {
    return create_thread(entry, param, stack ? stack : 0x100000, flags & 4, id);
}
uint32_t ResumeThread(uint32_t h) { auto t = handles().as<ThreadObject>(h); return t ? t->resume() : ~0u; }
void ExitThread(uint32_t code) { exit_thread(code); }
uint32_t CloseHandle(uint32_t h) { if (handles().close(h)) return 1; set_last_error(6); return 0; }
void Sleep(uint32_t ms) {
    if (!ms) { sched_yield(); return; }
    if (ms > 50) { const std::array<uint32_t, 0> none{}; wait_objects(none, false, ms); return; } // interruptible at exit
    timespec t{time_t(ms / 1000), long(ms % 1000) * 1'000'000};
    clock_nanosleep(CLOCK_MONOTONIC, 0, &t, nullptr);
}
std::mutex g_event_mutex;
std::map<std::string, EventObject*, std::less<>> g_named_events; // kept for the process lifetime
uint32_t CreateEventA(uint32_t, uint32_t manual, uint32_t initial, const char* name) {
    set_last_error(0);
    if (!name) return handles().add(new EventObject(manual, initial));
    std::lock_guard l(g_event_mutex);
    auto [it, fresh] = g_named_events.try_emplace(name, nullptr);
    if (fresh) it->second = new EventObject(manual, initial);
    else set_last_error(183);
    it->second->retain();
    return handles().add(it->second);
}
uint32_t CreateMutexA(uint32_t, uint32_t owned, const char* name) { // one process, so a new name never exists already
    set_last_error(0);
    log::debug(Cat::Compat, "mutex {}", name ? name : "");
    return handles().add(new MutexObject(owned ? current_thread_id() : 0));
}
uint32_t ReleaseMutex(uint32_t h) { auto m = handles().as<MutexObject>(h); return m && m->unlock(current_thread_id()); }
uint32_t TerminateThread(uint32_t, uint32_t) { return 1; }      // the network threads end by themselves when their sockets close
uint32_t CreateSemaphoreA(uint32_t, uint32_t initial, uint32_t maximum, const char*) { set_last_error(0); return handles().add(new SemaphoreObject(int32_t(initial), int32_t(maximum))); }
uint32_t ReleaseSemaphore(uint32_t h, uint32_t n, int32_t* previous) {
    auto s = handles().as<SemaphoreObject>(h);
    if (!s) { set_last_error(6); return 0; }
    if (s->post(int32_t(n), previous)) return 1;
    set_last_error(298); // ERROR_TOO_MANY_POSTS
    return 0;
}
uint32_t SetEvent(uint32_t h) { auto e = handles().as<EventObject>(h); if (!e) return 0; e->set(); return 1; }
uint32_t ResetEvent(uint32_t h) { auto e = handles().as<EventObject>(h); if (!e) return 0; e->reset(); return 1; }
uint32_t WaitForSingleObject(uint32_t h, uint32_t ms) { return wait_objects({&h, 1}, false, ms); }
uint32_t WaitForMultipleObjects(uint32_t n, const uint32_t* h, uint32_t all, uint32_t ms) { return wait_objects({h, n}, all, ms); }

// A fair ticket lock. Windows 2000 handed critical sections over in arrival order; with an unfair lock the drawing
// thread re-acquires the menu lock for whole frames and starves the window thread, which delays mouse input.
struct CriticalSection { uint32_t debug, reserved, recursion, owner, next, serving; };
static_assert(sizeof(CriticalSection) == 24);
void InitializeCriticalSection(CriticalSection* c) { *c = {}; }
void DeleteCriticalSection(CriticalSection* c) { *c = {}; }
void EnterCriticalSection(CriticalSection* c) {
    const uint32_t me = current_thread_id();
    if (std::atomic_ref(c->owner).load(std::memory_order_relaxed) == me) { ++c->recursion; return; }
    const uint32_t ticket = std::atomic_ref(c->next).fetch_add(1);
    for (uint32_t s; (s = std::atomic_ref(c->serving).load(std::memory_order_acquire)) != ticket;)
        syscall(SYS_futex, &c->serving, FUTEX_WAIT_PRIVATE, s, nullptr, nullptr, 0);
    std::atomic_ref(c->owner).store(me, std::memory_order_relaxed);
    c->recursion = 1;
}
void LeaveCriticalSection(CriticalSection* c) {
    if (std::atomic_ref(c->owner).load(std::memory_order_relaxed) != current_thread_id()) return;
    if (--c->recursion) return;
    std::atomic_ref(c->owner).store(0, std::memory_order_relaxed);
    const uint32_t now = std::atomic_ref(c->serving).fetch_add(1, std::memory_order_seq_cst) + 1;
    if (std::atomic_ref(c->next).load(std::memory_order_seq_cst) != now) syscall(SYS_futex, &c->serving, FUTEX_WAKE_PRIVATE, 1 << 30, nullptr, nullptr, 0);
}
int32_t InterlockedIncrement(int32_t* v) { return std::atomic_ref(*v).fetch_add(1) + 1; }
int32_t InterlockedDecrement(int32_t* v) { return std::atomic_ref(*v).fetch_sub(1) - 1; }

std::mutex g_tls_mutex;
uint32_t g_tls_next = 0;
thread_local std::array<uint32_t, 64> t_tls{};
uint32_t TlsAlloc() { std::lock_guard l(g_tls_mutex); return g_tls_next < 64 ? g_tls_next++ : ~0u; }
uint32_t TlsGetValue(uint32_t i) { set_last_error(0); return i < 64 ? t_tls[i] : 0; }
uint32_t TlsSetValue(uint32_t i, uint32_t v) { if (i >= 64) return 0; t_tls[i] = v; return 1; }
uint32_t TlsFree(uint32_t) { return 1; }

// ---- time ------------------------------------------------------------------------------------------------
constexpr int64_t kFrequency = 3'579'545; // the ACPI timer every contemporary machine reported
uint32_t QueryPerformanceFrequency(int64_t* f) { *f = kFrequency; return 1; }
uint32_t QueryPerformanceCounter(int64_t* c) {
    const int64_t ns = monotonic_ns() - g_epoch + 60'000'000'000LL;
    *c = ns / 1'000'000'000 * kFrequency + ns % 1'000'000'000 * kFrequency / 1'000'000'000;
    return 1;
}
struct SystemTime { uint16_t year, month, weekday, day, hour, minute, second, ms; };
void GetLocalTime(SystemTime* s) {
    timespec t; clock_gettime(CLOCK_REALTIME, &t);
    tm v; localtime_r(&t.tv_sec, &v);
    *s = {uint16_t(v.tm_year + 1900), uint16_t(v.tm_mon + 1), uint16_t(v.tm_wday), uint16_t(v.tm_mday), uint16_t(v.tm_hour), uint16_t(v.tm_min), uint16_t(v.tm_sec), uint16_t(t.tv_nsec / 1'000'000)};
}
void GetSystemTime(SystemTime* s) {
    timespec t; clock_gettime(CLOCK_REALTIME, &t);
    tm v; gmtime_r(&t.tv_sec, &v);
    *s = {uint16_t(v.tm_year + 1900), uint16_t(v.tm_mon + 1), uint16_t(v.tm_wday), uint16_t(v.tm_mday), uint16_t(v.tm_hour), uint16_t(v.tm_min), uint16_t(v.tm_sec), uint16_t(t.tv_nsec / 1'000'000)};
}
uint32_t SetSystemTime(const SystemTime*) { set_last_error(1314); return 0; }  // the game never gets to change the clock
uint32_t SetLocalTime(const SystemTime*) { set_last_error(1314); return 0; }
uint32_t GetTimeZoneInformation(uint8_t* z) {
    std::memset(z, 0, 172);
    const time_t now = time(nullptr);
    tm v; localtime_r(&now, &v);
    const int32_t bias = int32_t(-v.tm_gmtoff / 60);
    std::memcpy(z, &bias, 4);
    return 0;
}

// ---- resources -------------------------------------------------------------------------------------------
// Handles are the address of the 16-byte resource data entry.
uint32_t find_resource_dir(addr base, addr dir, const char* key) {
    const uint32_t named = ref<uint16_t>(dir + 12), ids = ref<uint16_t>(dir + 14);
    const uint32_t id = to_guest(key);
    for (uint32_t i = 0; i < named + ids; ++i) {
        const uint32_t name = ref<uint32_t>(dir + 16 + i * 8), child = ref<uint32_t>(dir + 20 + i * 8);
        bool match = !key;
        if (key && id < 0x10000) match = name == id;
        else if (key && (name >> 31)) {
            const addr s = base + (name & 0x7fffffff);
            const uint32_t n = ref<uint16_t>(s);
            match = std::strlen(key) == n;
            for (uint32_t k = 0; match && k < n; ++k) match = toupper(key[k]) == toupper(ref<uint16_t>(s + 2 + k * 2));
        }
        if (match) return child;
    }
    return 0;
}
uint32_t FindResourceA(uint32_t module, const char* name, const char* type) {
    const addr image = module ? module : find_module("")->base;
    const addr nt = image + ref<uint32_t>(image + 0x3c);
    const addr base = image + ref<uint32_t>(nt + 24 + 96 + 16);
    uint32_t at = find_resource_dir(base, base, type);
    if (at >> 31) at = find_resource_dir(base, base + (at & 0x7fffffff), name);
    if (at >> 31) at = find_resource_dir(base, base + (at & 0x7fffffff), nullptr);
    if (!at) { set_last_error(1814); return 0; }
    return base + at;
}
uint32_t LoadResource(uint32_t module, uint32_t res) { return res ? (module ? module : find_module("")->base) + ref<uint32_t>(res) : 0; }
uint32_t LockResource(uint32_t data) { return data; }
uint32_t SizeofResource(uint32_t, uint32_t res) { return res ? ref<uint32_t>(res + 4) : 0; }


// ---- drives and configuration files -----------------------------------------------------------------------
// C: holds the game, D: is its disc.
uint32_t GetLogicalDrives() { return 1 << 2 | 1 << 3; }
uint32_t GetDiskFreeSpaceA(const char*, uint32_t* sectors, uint32_t* bytes, uint32_t* free_clusters, uint32_t* clusters) {
    // The cache code multiplies these as signed 32-bit numbers, so 1 GB is the most that can be reported safely.
    struct statvfs v{};
    uint64_t room = 1ull << 30;
    if (statvfs(g_options.overlay_dir.c_str(), &v) == 0) room = std::min<uint64_t>(room, uint64_t(v.f_bavail) * v.f_frsize);
    *sectors = 8; *bytes = 512; *free_clusters = uint32_t(room / 4096); *clusters = 1 << 19;
    return 1;
}
uint32_t GetFullPathNameA(const char* name, uint32_t room, char* out, addr* file) {
    std::string s = name;
    if (s.size() < 2 || s[1] != ':') s = s.starts_with('\\') ? "C:" + s : std::string(kGuestDir) + "\\" + s;
    if (room <= s.size()) return uint32_t(s.size() + 1);
    std::memcpy(out, s.c_str(), s.size() + 1);
    if (file) *file = to_guest(out) + uint32_t(s.rfind('\\') + 1);
    return uint32_t(s.size());
}
uint32_t GetDriveTypeA(const char* root) { const char c = root && root[0] ? char(root[0] | 32) : 'c'; return c == 'c' ? 3 : c == 'd' ? 5 : 1; }
uint32_t GetVolumeInformationA(const char* root, char* name, uint32_t room, uint32_t* serial, uint32_t* component, uint32_t* flags, char* system, uint32_t system_room) {
    const uint32_t type = GetDriveTypeA(root);
    if (type == 1) { set_last_error(3); return 0; }
    const auto give = [](char* out, uint32_t n, const char* s) { if (out && n) { std::strncpy(out, s, n - 1); out[n - 1] = 0; } };
    give(name, room, type == 5 ? "IRONJOHN" : "");
    give(system, system_room, type == 5 ? "CDFS" : "NTFS");
    if (serial) *serial = 0x13131313;
    if (component) *component = 255;
    if (flags) *flags = 0;
    return 1;
}
struct Ini { std::vector<std::string> lines; };
std::mutex g_ini_mutex;
std::string trim(std::string_view s) { while (!s.empty() && isspace(uint8_t(s.front()))) s.remove_prefix(1); while (!s.empty() && isspace(uint8_t(s.back()))) s.remove_suffix(1); return std::string(s); }
bool same(std::string_view a, std::string_view b) { return a.size() == b.size() && strncasecmp(a.data(), b.data(), a.size()) == 0; }
// The game names its file without a folder and changes the current directory, so a bare name means the game's folder.
std::filesystem::path ini_path(const char* file, bool write) {
    const std::string_view n(file);
    return host_path(n.find_first_of("\\/") == n.npos ? std::string(kGuestDir) + "\\" + file : std::string(file), write);
}
Ini read_ini(const char* file) {
    Ini ini;
    std::ifstream in(ini_path(file, false), std::ios::binary);
    for (std::string line; std::getline(in, line);) { if (line.ends_with('\r')) line.pop_back(); ini.lines.push_back(std::move(line)); }
    return ini;
}
// Index of the key's line, or of the line where it belongs; found tells which. npos: no such section.
size_t find_key(const Ini& ini, std::string_view section, std::string_view key, bool& found) {
    found = false;
    for (size_t i = 0; i < ini.lines.size(); ++i) {
        const std::string head = trim(ini.lines[i]);
        if (head.size() < 2 || head.front() != '[' || head.back() != ']' || !same(trim(std::string_view(head).substr(1, head.size() - 2)), section)) continue;
        size_t last = i + 1;
        for (size_t k = i + 1; k < ini.lines.size(); ++k) {
            const std::string line = trim(ini.lines[k]);
            if (line.starts_with('[')) break;
            if (!line.empty()) last = k + 1;
            const auto eq = line.find('=');
            if (eq != line.npos && !line.starts_with(';') && same(trim(std::string_view(line).substr(0, eq)), key)) { found = true; return k; }
        }
        return last;
    }
    return std::string::npos;
}
uint32_t give_string(const std::string& s, char* out, uint32_t room) {
    if (!room) return 0;
    const uint32_t n = std::min(uint32_t(s.size()), room - 1);
    std::memcpy(out, s.data(), n);
    out[n] = 0;
    return n;
}
uint32_t GetPrivateProfileStringA(const char* section, const char* key, const char* fallback, char* out, uint32_t room, const char* file) {
    std::lock_guard l(g_ini_mutex);
    std::string v = fallback ? fallback : "";
    if (!section || !key) return give_string("", out, room); // listing is not used by the game
    const Ini ini = read_ini(file);
    bool found;
    const size_t at = find_key(ini, section, key, found);
    if (found) {
        v = trim(std::string_view(ini.lines[at]).substr(ini.lines[at].find('=') + 1));
        if (v.size() >= 2 && (v.front() == '"' || v.front() == '\'') && v.back() == v.front()) v = v.substr(1, v.size() - 2);
    }
    return give_string(v, out, room);
}
uint32_t WritePrivateProfileStringA(const char* section, const char* key, const char* value, const char* file) {
    std::lock_guard l(g_ini_mutex);
    if (!section || !key) return 1;
    Ini ini = read_ini(file);
    bool found;
    size_t at = find_key(ini, section, key, found);
    if (!value) { if (found) ini.lines.erase(ini.lines.begin() + ptrdiff_t(at)); }
    else {
        const std::string line = std::string(key) + "=" + value;
        if (found) ini.lines[at] = line;
        else if (at == std::string::npos) { ini.lines.push_back("[" + std::string(section) + "]"); ini.lines.push_back(line); }
        else ini.lines.insert(ini.lines.begin() + ptrdiff_t(at), line);
    }
    const auto path = ini_path(file, true);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    for (const auto& s : ini.lines) out << s << "\r\n";
    out.flush();
    if (path.empty() || !out) { set_last_error(5); return 0; }
    return 1;
}
uint32_t GetPrivateProfileIntA(const char* section, const char* key, uint32_t fallback, const char* file) {
    std::lock_guard l(g_ini_mutex);
    const Ini ini = read_ini(file);
    bool found;
    const size_t at = find_key(ini, section, key, found);
    return found ? uint32_t(std::strtol(ini.lines[at].c_str() + ini.lines[at].find('=') + 1, nullptr, 10)) : fallback;
}
uint32_t GetProfileIntA(const char*, const char* key, uint32_t fallback) { return strcasecmp(key, "Verbosity") == 0 && log::enabled(log::Level::Trace) ? 5 : fallback; } // win.ini; the graphics layer's log level

// ---- movable memory: a handle is the block itself -------------------------------------------------------------
addr GlobalAlloc(uint32_t flags, uint32_t n) { return alloc(n, flags & 0x40); }
uint32_t GlobalFree(addr p) { guest::free(p); return 0; }
uint32_t GlobalSize(addr p) { return uint32_t(alloc_size(p)); }
uint32_t GlobalUnlock(addr) { return 0; }
addr GlobalHandle(addr p) { return p; }

void OutputDebugStringA(const char* s) { log::debug(Cat::Compat, "debug output: {}", s); }
} // namespace

std::span<const uint8_t> find_resource(uint32_t module, const char* name, const char* type) {
    const uint32_t r = FindResourceA(module, name, type);
    return r ? std::span<const uint8_t>(ptr<uint8_t>(LoadResource(module, r)), SizeofResource(module, r)) : std::span<const uint8_t>{};
}
uint32_t now_ms() { return uint32_t((monotonic_ns() - g_epoch) / 1'000'000 + 60'000); }
uint32_t clock_ms() { return now_ms(); }
void sleep_until_ms(uint32_t due) {
    while (!has_exited()) {
        const int64_t left = int32_t(due - now_ms());
        if (left <= 0) return;
        const int64_t target = left > 50 ? monotonic_ns() + 50'000'000 : g_epoch + (int64_t((monotonic_ns() - g_epoch) / 1'000'000) + left) * 1'000'000;
        const timespec t{time_t(target / 1'000'000'000), long(target % 1'000'000'000)};
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, nullptr);
    }
}

void register_kernel32() {
    constexpr const char* k = "kernel32";
    IJH_EXPORT(k, GetCommandLineW); IJH_EXPORT(k, GetModuleFileNameW); IJH_EXPORT(k, SetEnvironmentVariableW); IJH_EXPORT(k, SetConsoleCtrlHandler);
    IJH_EXPORT(k, GetConsoleMode); IJH_EXPORT(k, SetConsoleMode); IJH_EXPORT(k, ReadConsoleInputA); IJH_EXPORT(k, WriteConsoleA); IJH_EXPORT(k, SetProcessWorkingSetSize);
    IJH_EXPORT(k, lstrcpyA); IJH_EXPORT(k, lstrlenA); IJH_EXPORT(k, VirtualQuery); IJH_EXPORT(k, CreateSemaphoreA); IJH_EXPORT(k, ReleaseSemaphore);
    IJH_EXPORT(k, GetLogicalDrives); IJH_EXPORT(k, GetDiskFreeSpaceA); IJH_EXPORT(k, GetFullPathNameA); IJH_EXPORT(k, GetPrivateProfileIntA); IJH_EXPORT(k, GetProfileIntA); IJH_EXPORT(k, GlobalHandle);
    IJH_EXPORT(k, GetVersion); IJH_EXPORT(k, GetVersionExA); IJH_EXPORT(k, GetCommandLineA); IJH_EXPORT(k, GetStartupInfoA);
    IJH_EXPORT(k, GetModuleHandleA); IJH_EXPORT(k, LoadLibraryA); IJH_EXPORT(k, FreeLibrary); IJH_EXPORT(k, GetProcAddress); IJH_EXPORT(k, GetModuleFileNameA);
    IJH_EXPORT(k, GetEnvironmentStrings); IJH_EXPORT(k, GetEnvironmentStringsW); IJH_EXPORT(k, FreeEnvironmentStringsA); IJH_EXPORT(k, FreeEnvironmentStringsW);
    IJH_EXPORT(k, GetEnvironmentVariableA); IJH_EXPORT(k, SetEnvironmentVariableA);
    IJH_EXPORT(k, GetCurrentProcess); IJH_EXPORT(k, GetCurrentThread); IJH_EXPORT(k, GetCurrentProcessId); IJH_EXPORT(k, GetCurrentThreadId);
    IJH_EXPORT(k, ExitProcess); IJH_EXPORT(k, TerminateProcess); IJH_EXPORT(k, GetLastError); IJH_EXPORT(k, SetLastError); IJH_EXPORT(k, SetErrorMode);
    IJH_EXPORT(k, SetUnhandledExceptionFilter); IJH_EXPORT(k, UnhandledExceptionFilter); IJH_EXPORT(k, IsBadCodePtr);
    export_symbol(k, "IsBadReadPtr", stdcall_thunk<IsBadPtr>("IsBadReadPtr")); export_symbol(k, "IsBadWritePtr", stdcall_thunk<IsBadPtr>("IsBadWritePtr"));
    IJH_EXPORT(k, GlobalMemoryStatus); IJH_EXPORT(k, IsProcessorFeaturePresent);
    IJH_EXPORT(k, HeapCreate); IJH_EXPORT(k, HeapDestroy); IJH_EXPORT(k, HeapAlloc); IJH_EXPORT(k, HeapReAlloc); IJH_EXPORT(k, HeapFree); IJH_EXPORT(k, HeapSize);
    IJH_EXPORT(k, VirtualAlloc); IJH_EXPORT(k, VirtualFree);
    IJH_EXPORT(k, CreateThread); IJH_EXPORT(k, ResumeThread); IJH_EXPORT(k, ExitThread); IJH_EXPORT(k, CloseHandle); IJH_EXPORT(k, Sleep);
    IJH_EXPORT(k, CreateEventA); IJH_EXPORT(k, SetEvent); IJH_EXPORT(k, ResetEvent); IJH_EXPORT(k, WaitForSingleObject); IJH_EXPORT(k, WaitForMultipleObjects);
    IJH_EXPORT(k, InitializeCriticalSection); IJH_EXPORT(k, DeleteCriticalSection); IJH_EXPORT(k, EnterCriticalSection); IJH_EXPORT(k, LeaveCriticalSection);
    IJH_EXPORT(k, InterlockedIncrement); IJH_EXPORT(k, InterlockedDecrement);
    IJH_EXPORT(k, TlsAlloc); IJH_EXPORT(k, TlsGetValue); IJH_EXPORT(k, TlsSetValue); IJH_EXPORT(k, TlsFree);
    IJH_EXPORT(k, QueryPerformanceFrequency); IJH_EXPORT(k, QueryPerformanceCounter); IJH_EXPORT(k, GetLocalTime); IJH_EXPORT(k, GetTimeZoneInformation);
    IJH_EXPORT(k, FindResourceA); IJH_EXPORT(k, LoadResource); IJH_EXPORT(k, LockResource); IJH_EXPORT(k, SizeofResource);
    IJH_EXPORT(k, OutputDebugStringA); IJH_EXPORT(k, CreateMutexA); IJH_EXPORT(k, ReleaseMutex); IJH_EXPORT(k, TerminateThread);
    IJH_EXPORT(k, GetSystemTime); IJH_EXPORT(k, SetSystemTime); IJH_EXPORT(k, SetLocalTime); IJH_EXPORT(k, GetDriveTypeA); IJH_EXPORT(k, GetVolumeInformationA);
    IJH_EXPORT(k, GetPrivateProfileStringA); IJH_EXPORT(k, WritePrivateProfileStringA);
    IJH_EXPORT(k, GlobalAlloc); IJH_EXPORT(k, GlobalFree); IJH_EXPORT(k, GlobalSize); IJH_EXPORT(k, GlobalUnlock);
}

void install(const Options& o, Host& host) {
    init_memory();
    g_options = o;
    g_host = &host;
    register_kernel32();
    register_files();
    register_locale();
    register_user32();
    register_misc();
    register_ddraw();
    register_dinput();
    register_miles();
    register_smack();
}
void shutdown() { shutdown_audio(); }
} // namespace ijh::win32
