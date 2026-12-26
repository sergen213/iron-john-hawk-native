// What scripts remember between levels: small stores in memory that they open like files, by numbers of 0 to 15.
#include "port/screens.h"
#include "port/script_engine.h"
#include <utility>

namespace ijh::port::screen {
using namespace guest;
namespace {
struct Open {                             // 0x45b4f0; in one of two lists
    addr next;
    addr kind;                            // functions of the original: a store, or a file on the disk, which no script opens
    addr store;
};
constexpr addr kOpen = 0x45b4f0, kStore = 0x4449cc;
addr& first_free() { return ref<addr>(0x45b5b0); }
addr& first_used() { return ref<addr>(0x45b5b4); }
Open& entry(uint32_t n) { return ref<Open>(kOpen + (n & 0xffff) * addr(sizeof(Open))); }

bool open_store(addr name, uint8_t mode, uint16_t& number) {
    if (!first_free()) return false;
    const addr store = engine::call(0x418f88, {.eax = name, .edx = mode});
    if (!store) return false;
    const addr e = first_free();
    first_free() = ref<Open>(e).next;
    ref<Open>(e) = {.next = first_used(), .kind = kStore, .store = store};
    first_used() = e;
    number = uint16_t((e - kOpen) / sizeof(Open));
    return true;
}
void close_store(uint32_t number) {
    Open& e = entry(number);
    engine::call(0x41909c, {.eax = e.store});
    e.store = 0;
    addr* before = &first_used();
    while (*before != to_guest(&e)) before = &ref<Open>(*before).next;
    *before = e.next;
    e.next = first_free();
    first_free() = to_guest(&e);
}
template <addr Function> uint32_t transfer(const Regs& r) { return engine::call(Function, {.eax = r.eax, .ecx = entry(r.ecx).store, .edx = r.edx, .ebx = r.ebx}); }

// ---- for the comparison ----
// The original finds the functions of a store by way of its kind. In a rehearsal they have to be those of the rehearsal, which do nothing for real.
addr rehearsed_kind() {
    static const addr table = [] {
        const addr t = alloc(12);
        for (addr n = 0; n < 3; ++n) ref<addr>(t + n * 4) = rehearsal::in_rehearsal(*effects(), ref<addr>(kStore + n * 4));
        return t;
    }();
    return table;
}
template <uint32_t Regs::* Number> bool prove_use(rehearsal::Subject s, Call& c) {
    s.effects = effects();
    Open& e = entry(c.r.*Number);
    const addr kind = std::exchange(e.kind, rehearsed_kind());
    const Regs before = c.r;
    const bool good = rehearsal::agree(s, c.r, true);
    e.kind = kind;
    c.r = before;
    s.run(c);
    return good;
}

struct Given { char name[16]; uint16_t number; };
Given& given() { static const addr a = alloc(sizeof(Given)); return ref<Given>(a); }
void vary_list(std::mt19937& r, Regs& regs) {
    constexpr uint32_t kCount = 16;
    first_free() = first_used() = 0;
    uint32_t some = 0;
    for (uint32_t n = 0; n < kCount; ++n) {
        const uint32_t k = (n * 5 + 3) % kCount;
        const bool used = n == 0 || r() % 2;
        addr& list = used ? first_used() : first_free();
        entry(k) = {.next = list, .kind = rehearsed_kind(), .store = used ? 0x1000 + addr(r() % 0x1000) : 0};
        list = to_guest(&entry(k));
        if (used && r() % 3) some = k;
        else if (n == 0) some = k;
    }
    given() = {.name = "STORE", .number = 0};
    regs.eax = r() % 500; regs.ecx = some | r() << 16; regs.edx = r() % 500; regs.ebx = r() % 500;
}
void vary_open(std::mt19937& r, Regs& regs) {
    vary_list(r, regs);
    if (r() % 8 == 0) first_free() = 0;
    regs.eax = to_guest(given().name); regs.edx = r() % 2; regs.ebx = to_guest(&given().number);
}
void vary_close(std::mt19937& r, Regs& regs) { vary_list(r, regs); regs.eax = regs.ecx; }
void number_at_ebx(const Regs& r, std::vector<Function::Output>& out) { out.push_back({r.ebx, 2}); }
void on_open(Call& c) { c.r.eax = open_store(c.r.eax, uint8_t(c.r.edx), ref<uint16_t>(c.r.ebx)); }
void on_close(Call& c) { close_store(c.r.eax); }
void on_write(Call& c) { c.r.eax = transfer<0x4190a4>(c.r); }
void on_read(Call& c) { c.r.eax = transfer<0x419198>(c.r); }

// Scripts write when a level leads to the next one and read there.
constexpr rehearsal::Subject kClose{0x4058f0, on_close, 0, 0}, kWrite{0x40593c, on_write, 0, ~0u}, kRead{0x405964, on_read, 0, ~0u};
constexpr Trial kRelated[] = {{kClose, vary_close, 2000}, {kWrite, vary_list, 2000}, {kRead, vary_list, 2000}};
bool prove_open(Call& c, addr original) { return prove_with(kRelated, {{0x405888, on_open, 0, ~0u, number_at_ebx}, vary_open, 2000}, c, original); }

// Never needed: 0x405820 0x4057a0 0x4057b4 0x4057bc are for files instead of stores, which no script opens.
// Goes with them: 0x4057c4 0x4057d8 0x4057e0
constexpr Function kFunctions[] = {
    {.where = 0x405888, .name = "open a store for a script", .run = on_open, .prologue = 7, .prove = prove_open},
    {.where = 0x4058f0, .name = "close what a script has open", .run = on_close, .prologue = 7, .result = 0, .prove = [](Call& c, addr) { return prove_use<&Regs::eax>(kClose, c); }},
    {.where = 0x40593c, .name = "write for a script", .run = on_write, .prologue = 10, .prove = [](Call& c, addr) { return prove_use<&Regs::ecx>(kWrite, c); }},
    {.where = 0x405964, .name = "read for a script", .run = on_read, .prologue = 10, .prove = [](Call& c, addr) { return prove_use<&Regs::ecx>(kRead, c); }},
};
} // namespace
std::span<const Function> file_functions() { return kFunctions; }
} // namespace ijh::port::screen
