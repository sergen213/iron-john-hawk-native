// The program's own diagnostics: 0x40697c(format, ...) for its log and 0x406a7c(format, ...) for errors that end it.
// The original could show the first only on a monochrome adapter and the second only in ERROR.LOG.
#include "core/log.h"
#include "game/game.h"
#include "runtime/guest.h"
#include "win32/host.h"
#include <cstdio>
#include <mutex>

namespace ijh::game {
using namespace guest;
namespace {
std::mutex g_mutex;
std::string g_fatal;
addr g_original_fatal = 0;

// printf with arguments from the guest's stack.
std::string format_guest(const char* f, const uint32_t* a) {
    std::string out;
    while (*f) {
        if (*f != '%') { out += *f++; continue; }
        std::string spec = "%";
        for (++f; *f && std::strchr("-+ #0123456789.*", *f); ++f) { if (*f == '*') spec += std::to_string(int32_t(*a++)); else spec += *f; }
        while (*f == 'l' || *f == 'h' || *f == 'L') ++f;
        const char c = *f ? *f++ : '%';
        char text[512];
        text[0] = 0;
        if (c == '%') out += '%';
        else if (std::strchr("diouxXc", c)) { spec += c; std::snprintf(text, sizeof text, spec.c_str(), *a++); }
        else if (std::strchr("eEfgG", c)) { double d; std::memcpy(&d, a, 8); a += 2; spec += c; std::snprintf(text, sizeof text, spec.c_str(), d); }
        else if (c == 's') { spec += c; const uint32_t p = *a++; std::snprintf(text, sizeof text, spec.c_str(), p < 0x10000 ? "(null)" : ptr<char>(p)); }
        else out += '%', out += c;
        out += text;
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return win32::to_utf8(out);
}
void message(Call& c) { log::debug(log::Cat::Simulation, "{}", format_guest(ptr<char>(c.args[0]), c.args + 1)); c.r.eax = 0; }
void fatal(Call& c) {
    const std::string s = format_guest(ptr<char>(c.args[0]), c.args + 1);
    log::error(log::Cat::Simulation, "the game gave up: {} (from {})", s, describe(c.r.eip));
    { std::lock_guard l(g_mutex); if (g_fatal.empty()) g_fatal = s; }
    c.r.eax = call(g_original_fatal, {c.args[0], c.args[1], c.args[2], c.args[3], c.args[4], c.args[5]});
}
} // namespace

std::string fatal_message() { std::lock_guard l(g_mutex); return g_fatal; }
void install_messages() {
    hook(0x40697c, "log", &message, 0, 5);
    g_original_fatal = hook(0x406a7c, "fatal error", &fatal, 0, 11);
}
} // namespace ijh::game
