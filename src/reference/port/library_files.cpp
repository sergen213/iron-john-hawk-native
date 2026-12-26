// The file functions of the C library that the original was built with, led to ours.
#include "port/resources_files.h"
#include "reference/program.h"
#include "reference/runtime/program.h"
#include <cstring>

namespace ijh::port::files {
using namespace guest;
namespace {
// Streams that were open before, such as the one for error messages, stay with the library.
struct Library { addr close, read, write, seek, tell, get, unget, print; } g_library;

void on_open(Call& c) { c.r.eax = open(ptr<char>(c.r.eax), ptr<char>(c.r.edx)); }
void on_close(Call& c) { c.r.eax = is_stream(c.r.eax) ? uint32_t(close(c.r.eax)) : call_with(g_library.close, c.r); }
void on_read(Call& c) { c.r.eax = is_stream(c.r.ecx) ? read(ptr(c.r.eax), c.r.edx, c.r.ebx, c.r.ecx) : call_with(g_library.read, c.r); }
void on_write(Call& c) { c.r.eax = is_stream(c.r.ecx) ? write(ptr(c.r.eax), c.r.edx, c.r.ebx, c.r.ecx) : call_with(g_library.write, c.r); }
void on_seek(Call& c) { c.r.eax = is_stream(c.r.eax) ? uint32_t(seek(c.r.eax, int32_t(c.r.edx), c.r.ebx)) : call_with(g_library.seek, c.r); }
void on_tell(Call& c) { c.r.eax = is_stream(c.r.eax) ? uint32_t(tell(c.r.eax)) : call_with(g_library.tell, c.r); }
void on_get(Call& c) { c.r.eax = is_stream(c.r.eax) ? uint32_t(get(c.r.eax)) : call_with(g_library.get, c.r); }
void on_unget(Call& c) {
    if (!is_stream(c.r.edx)) c.r.eax = call_with(g_library.unget, c.r);
    else unget(int(c.r.eax), c.r.edx);
}
void on_print(Call& c) { // fprintf(stream, format, ...), all on the stack
    static const addr text = alloc(0x2000), arguments = alloc(4);
    if (!is_stream(c.args[0])) { c.r.eax = call(g_library.print, {c.args[0], c.args[1], c.args[2], c.args[3], c.args[4], c.args[5], c.args[6], c.args[7], c.args[8], c.args[9]}); return; }
    ref<uint32_t>(arguments) = to_guest(c.args + 2);
    Regs r{};
    r.eax = text; r.edx = c.args[1]; r.ebx = arguments;
    c.r.eax = call_with(0x4331d9, r);        // vsprintf
    write(ptr(text), 1, uint32_t(std::strlen(ptr<char>(text))), c.args[0]);
}
void on_exists(Call& c) { c.r.eax = exists(ptr<char>(c.r.eax)) ? 0 : ~0u; }
void on_remove(Call& c) { c.r.eax = remove(ptr<char>(c.r.eax)) ? 0 : ~0u; }
uint32_t on_copy(const char* from, const char* to, uint32_t) { return copy(from, to); }
uint32_t on_make_folder(const char* name, uint32_t) { return make_folder(name); }
uint32_t on_remove_folder(const char* name) { return remove_folder(name); }
} // namespace

void install_in_original() {
    hook(0x432658, "fopen", &on_open, 0, 6);
    g_library.close = hook(0x432938, "fclose", &on_close, 0, 10);
    g_library.read = hook(0x4335a5, "fread", &on_read, 0, 6);
    g_library.write = hook(0x4337aa, "fwrite", &on_write, 0, 6);
    g_library.seek = hook(0x433c7b, "fseek", &on_seek, 0, 5);
    g_library.tell = hook(0x434caa, "ftell", &on_tell, 0, 6);
    g_library.get = hook(0x434d03, "fgetc", &on_get, 0, 5);
    g_library.unget = hook(0x434eab, "ungetc", &on_unget, 0, 6);
    g_library.print = hook(0x432917, "fprintf", &on_print, 0, 5);
    hook(0x433ba4, "access", &on_exists, 0, 5);
    hook(0x4374cb, "remove", &on_remove, 0, 10);
    ref<addr>(0x43f4b0) = stdcall_thunk<&on_copy>("CopyFileA");
    ref<addr>(0x43f4b4) = stdcall_thunk<&on_make_folder>("CreateDirectoryA");
    ref<addr>(0x43f5ac) = stdcall_thunk<&on_remove_folder>("RemoveDirectoryA");
}
} // namespace ijh::port::files
