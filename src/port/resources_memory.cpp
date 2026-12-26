// The program's heap: blocks with their size in front, and a count of what is used.
#include "port/resources.h"
#include "port/resources_journal.h"
#include "port/script_rehearsal.h"
#include <atomic>
#include <format>

namespace ijh::port::resource {
using namespace guest;
namespace {
constexpr uint32_t kHeader = 4;
bool ready() { return ref<uint32_t>(0x4467f4); }
} // namespace
int32_t& used_memory() { return ref<int32_t>(0x469348); }
int32_t& free_memory() { return ref<int32_t>(0x46934c); }
namespace {
// Any thread. The original has a lock for these two.
void count(int32_t bytes) {
    std::atomic_ref(free_memory()).fetch_sub(bytes);
    std::atomic_ref(used_memory()).fetch_add(bytes);
}
} // namespace

void give_up(const std::string& message) { call(0x406a7c, {guest::strdup("%s"), guest::strdup(message)}); }

addr allocate_quietly(uint32_t bytes) {
    if (!ready()) { Regs r{}; r.eax = bytes; return call_with(0x432d48, r); } // malloc
    const addr block = journal::allocate(bytes + kHeader);
    if (!block) return 0;
    ref<uint32_t>(block) = bytes;
    count(int32_t(bytes + kHeader));
    return block + kHeader;
}
// While a script operation only rehearses, memory is only noted.
addr allocate(uint32_t bytes) {
    if constexpr (kReference) if (rehearsal::active()) { Regs r{}; r.eax = bytes; return rehearsal::call(0x40b898, r, {}); }
    const addr block = allocate_quietly(bytes);
    if (!block && ready()) give_up(std::format("MEM: Allocation Failed. Free Mem:{} Attempt:{}", ref<uint32_t>(0x46934c), bytes));
    return block;
}
void release(addr& block) {
    if constexpr (kReference) if (rehearsal::active()) { Regs r{}; r.eax = guest::to_guest(&block); rehearsal::call(0x40b8f8, r, {}); return; }
    const addr start = block - kHeader;
    count(-int32_t(ref<uint32_t>(start) + kHeader));
    journal::release(start);
    block = 0;
}

namespace {
void pointer(const Call& c, Outputs& out) { out.push_back({c.r.eax, 4}); }
constexpr Function kFunctions[] = {
    {.where = 0x40b804, .name = "allocate quietly", .run = [](Call& c) { c.r.eax = allocate_quietly(c.r.eax); }, .prologue = 6},
    {.where = 0x40b898, .name = "allocate", .run = [](Call& c) { c.r.eax = allocate(c.r.eax); }, .prologue = 6},
    {.where = 0x40b8f8, .name = "free", .run = [](Call& c) { release(ref<addr>(c.r.eax)); c.r.eax = 1; }, .prologue = 6, .outputs = pointer},
};
} // namespace
Functions memory_functions() { return listed<kFunctions>(); }
} // namespace ijh::port::resource
