// The program's messages and its end after an error, and small parts that belong nowhere else.
#include "core/log.h"
#include "port/port.h"
#include "port/script_engine.h"
#include "port/start_data.h"
#include "port/system_platform.h"
#include <cstring>
#include <iterator>

namespace ijh::port {
using namespace guest;
namespace {
addr& after_error() { return ref<addr>(0x45fe4c); }           // what the program has to do before it ends

// What the program tells about itself goes to our log (src/game/messages.cpp), and with it the original's settings for where to show it.
void start_messages(Call& c) { after_error() = c.args[0]; c.r.eax = 0; }
void message(Call& c) { c.r.eax = 0; }
void end_after_error(Call& c) {                               // (format, text)
    constexpr uint32_t kExitCode = 0xff;
    const bool as_parameter = !std::strcmp(ptr<const char>(c.args[0]), "%s");
    if (after_error()) call_with(after_error(), {.eax = c.args[as_parameter ? 1 : 0], .ecx = 0, .edx = 0, .ebx = 0, .esi = 0, .edi = 0, .ebp = 0, .esp = 0, .eflags = 0, .eip = 0});
    request_exit(kExitCode);
    exit_thread(kExitCode);
}

void ask_again(Call& c) {                                     // a question with the answers Retry and Cancel
    c.r.eax = platform::ask_again(c.r.eax);
}

// Another program comes to the front, or this one again. The devices belong to that program meanwhile.
void change_focus(Call& c) {
    struct Handler { addr function, parameter; };
    const Handler& handler = ref<Handler>(0x5129c8);
    uint32_t& may_use_devices = ref<uint32_t>(0x5129d4);
    const bool leaves = uint8_t(c.r.eax);
    const auto tell = [&] { engine::call(handler.function, {.eax = leaves, .edx = handler.parameter}); };
    if (leaves) { may_use_devices = 0; tell(); }
    else { tell(); may_use_devices = 1; }
}
void nothing(Call&) {}

// ---- of the C library that the original was built with ----------------------------------------------------------------------------------------------------
void random_state(Call& c) {                                  // where the last random number is
    static const addr state = [] { const addr a = alloc(4); ref<uint32_t>(a) = 1; return a; }();
    c.r.eax = state;
}
void library_memory(Call& c) { c.r.eax = alloc(c.r.eax, false); }

// Never needed: 0x402b80 0x402b86 0x402ba0 0x402bc3 write messages into the memory of a second, monochrome screen, and 0x406b0c stops in a debugger; 0x40b958
// and 0x40ba30 look up what the library calls an error, for the log only; 0x404788 and 0x42ffac do nothing.
// Goes with them: 0x405ba0 0x4078b8 0x407ef8 0x408414 0x4277ac
struct Part { addr where; const char* name; Handler run; };
constexpr Part kParts[] = {
    {0x4068f4, "start the messages", start_messages}, {0x40697c, "message", message}, {0x406a7c, "end after an error", end_after_error}, {0x4068b0, "ask for the disc", ask_again},
    {0x42c414, "change of the focus", change_focus}, {0x42c310, "nothing", nothing}, {0x40581c, "nothing", nothing}, {0x426990, "nothing", nothing},
    {0x434f65, "random state", random_state}, {0x432d48, "library memory", library_memory},
};
} // namespace

bool install_own() {
    size_t count = 0;
    for (const Functions list : {areas(), camera(), collision(), drawing(), levels(), light(), media(), physics(), search(), resources(), scripts(), screens()})
        for (const Listed& f : list) { hook(f.where, f.name, f.run, 0, 0); ++count; }
    for (const Part& p : kParts) hook(p.where, p.name, p.run, 0, 0);
    log::debug(log::Cat::Simulation, "{} functions stand for the original's", count + std::size(kParts));
    return put_start_data();
}
} // namespace ijh::port
