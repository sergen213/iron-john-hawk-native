// Files that scripts keep in memory, for example what the hero owns while he is in a side level. Up to 16, in blocks of 512 bytes.
#include "port/media.h"
#include "port/media_calls.h"
#include "port/media_trial.h"
#include <algorithm>
#include <cstring>
#include <strings.h>

namespace ijh::port::medium {
using namespace guest;
namespace {
constexpr int kStores = 16;
constexpr uint32_t kHeader = 8;                               // of a block
enum : uint8_t { Reads, Writes };
Store& store(int n) { return ref<Store>(0x4eed60 + addr(n) * addr(sizeof(Store))); }
Ptr<Store>& first_used() { return ref<Ptr<Store>>(0x4eefb0); }
Ptr<Store>& first_free() { return ref<Ptr<Store>>(0x4eefb4); }
bool is_named(const Store& s, const char* name) { return strcasecmp(ptr<const char>(s.name), name) == 0; }

void free_blocks(Store& s) {
    while (Store::Block* const b = s.start.next.get()) {
        const Ptr<Store::Block> next = b->next;
        give_back(s.start.next.value);
        s.start.next = next;
    }
}
void enter_next_block(Store& s) {
    s.before = s.before_next;
    s.offset = 0;
    s.before_next = s.before_next->next;
}
uint8_t* here(const Store& s) { return ptr<uint8_t>(s.before->next.value + kHeader + s.offset); }
// before->end is where the present block begins.
uint32_t position(const Store& s) { return s.before->end + s.offset; }
} // namespace

void start_stores() {
    first_used() = first_free() = {};
    for (int n = 0; n < kStores; ++n) {
        store(n).next = first_free();
        first_free().value = to_guest(&store(n));
    }
}
// Nothing if it is in use, if there is none to read, or if there is no room for another one.
Store* open_store(const char* name, uint8_t mode) {
    Store* s = first_used().get();
    while (s && !is_named(*s, name)) s = s->next.get();
    if (s) {
        if (s->is_open) return nullptr;
        if (mode == Writes) free_blocks(*s);
    } else {
        if (mode != Writes || !first_free()) return nullptr;
        const addr copy = take_memory(uint32_t(std::strlen(name)) + 1);
        if (!copy) return nullptr;
        std::strcpy(ptr<char>(copy), name);
        s = first_free().get();
        first_free() = s->next;
        s->next = first_used();
        first_used().value = to_guest(s);
        s->name = copy;
        s->start = {};
    }
    s->before = {};
    s->offset = Store::kBlock;                                // so that the first access enters the first block
    s->is_open = 1;
    s->mode = mode;
    s->before_next.value = to_guest(&s->start);
    if (mode == Writes) s->bytes = 0;
    return s;
}
void close_store(Store& s) { s.is_open = 0; }
uint32_t write_store(Store& s, const uint8_t* from, uint32_t size, uint32_t count) {
    uint32_t left = size * count;
    while (left) {
        if (s.offset >= Store::kBlock) {
            Store::Block& last = *s.before_next;
            last.next.value = take_memory(kHeader + Store::kBlock);
            if (!last.next) break;
            *last.next = {{}, last.end + Store::kBlock};
            enter_next_block(s);
        }
        const uint32_t n = std::min(Store::kBlock - s.offset, left);
        std::memcpy(here(s), from, n);
        from += n; left -= n; s.offset += n;
        s.bytes = std::max(s.bytes, position(s));
    }
    return (size * count - left) / size;
}
uint32_t read_store(Store& s, uint8_t* to, uint32_t size, uint32_t count) {
    const uint32_t at = s.before ? position(s) : 0;
    uint32_t left = size * count, done = 0;
    if (at + left > s.bytes) left = s.bytes - at;
    while (left) {
        if (s.offset >= Store::kBlock) enter_next_block(s);
        const uint32_t n = std::min(Store::kBlock - s.offset, left);
        std::memcpy(to, here(s), n);
        to += n; left -= n; s.offset += n; done += n;
    }
    return done / size;
}
// It must exist; the original crashes otherwise.
void delete_store(const char* name) {
    Ptr<Store>* link = &first_used();
    while (!is_named(**link, name)) link = &(*link)->next;
    Store& s = **link;
    *link = s.next;
    s.next = first_free();
    first_free().value = to_guest(&s);
    free_blocks(s);
    give_back(s.name);
}

// ---- the list of functions, with invented situations --------------------------------------------------------------------------
namespace {
using Random = std::mt19937;
using Outputs = std::vector<Function::Output>;
void blocks(const Call&, Outputs& out) {
    for (const Store* s = first_used().get(); s; s = s->next.get())
        for (addr b = s->start.next.value; b; b = ref<Store::Block>(b).next.value) out.push_back({b, kHeader + Store::kBlock});
}
const char* const kNames[] = {"HERO", "hero", "BAG", "TEMP", "X", ""};
addr text(const char* t) { const addr a = trial::memory(uint32_t(std::strlen(t)) + 1); std::strcpy(ptr<char>(a), t); return a; }
// Some stores, open or not, somewhere in their blocks.
void situation(Random& r, Call& c) {
    start_stores();
    const uint32_t used = r() % 4 == 0 ? kStores : 1 + r() % 4;
    for (uint32_t n = 0; n < used; ++n) {
        Store& s = *first_free();
        first_free() = s.next;
        s.next = first_used();
        first_used().value = to_guest(&s);
        s.name = text(kNames[r() % (std::size(kNames) - 1)]);
        const uint32_t count = r() % 5;
        s.start = {};
        Store::Block* last = &s.start;
        Store::Block* before = nullptr;
        const uint32_t in_use = r() % (count + 1);            // 0: none yet
        s.before_next.value = to_guest(&s.start);
        for (uint32_t k = 0; k < count; ++k) {
            const addr b = trial::memory(kHeader + Store::kBlock);
            for (uint32_t i = 0; i < Store::kBlock; i += 4) ref<uint32_t>(b + kHeader + i) = r();
            ref<Store::Block>(b) = {{}, last->end + Store::kBlock};
            last->next.value = b;
            if (k + 1 == in_use) before = last;
            last = ptr<Store::Block>(b);
            if (k + 1 == in_use) s.before_next.value = b;
        }
        s.before.value = to_guest(before);
        s.offset = before ? r() % (Store::kBlock + 1) : Store::kBlock;
        s.bytes = count ? std::max((count - 1) * Store::kBlock + 1 + uint32_t(r()) % Store::kBlock, before ? position(s) : 0) : 0;
        s.is_open = r() % 3 == 0;
        s.mode = r() % 2;
    }
    c.r.ecx = first_used().value;
    c.r.edx = r() % 8 == 0 ? 1 : 1 + r() % 40;                 // size and count of what is read or written
    c.r.ebx = r() % 60;
    c.r.eax = trial::memory(c.r.edx * c.r.ebx + 1);
}
void transfer(const Call& c, Outputs& out) { blocks(c, out); out.push_back({c.r.eax, c.r.edx * c.r.ebx}); }
constexpr auto kProve = &trial::prove;
constexpr Function kFunctions[] = {
    {.where = 0x418f50, .name = "start the stores", .run = [](Call&) { start_stores(); }, .prologue = 5, .result = 0, .vary_call = situation, .variations = 50, .prove = kProve},
    {.where = 0x418f88, .name = "open a store", .run = [](Call& c) { c.r.eax = to_guest(open_store(ptr<const char>(c.r.eax), uint8_t(c.r.edx))); }, .prologue = 7, .outputs = blocks,
     .vary_call = [](Random& r, Call& c) { situation(r, c); c.r.eax = text(kNames[r() % std::size(kNames)]); c.r.edx = r() % 3; }, .variations = 2000, .prove = kProve},
    {.where = 0x41909c, .name = "close a store", .run = [](Call& c) { close_store(ref<Store>(c.r.eax)); }, .prologue = 7, .result = 0,
     .vary_call = [](Random& r, Call& c) { situation(r, c); c.r.eax = first_used().value; }, .variations = 50, .prove = kProve},
    {.where = 0x4190a4, .name = "write to a store", .run = [](Call& c) { c.r.eax = write_store(ref<Store>(c.r.ecx), ptr<const uint8_t>(c.r.eax), c.r.edx, c.r.ebx); }, .prologue = 6, .outputs = transfer,
     .vary_call = [](Random& r, Call& c) {
         situation(r, c);
         for (uint32_t k = 0; k < c.r.edx * c.r.ebx; ++k) ref<uint8_t>(c.r.eax + k) = uint8_t(r());
     }, .variations = 2000, .prove = kProve},
    {.where = 0x419198, .name = "read from a store", .run = [](Call& c) { c.r.eax = read_store(ref<Store>(c.r.ecx), ptr<uint8_t>(c.r.eax), c.r.edx, c.r.ebx); }, .prologue = 6, .outputs = transfer, .vary_call = situation, .variations = 2000, .prove = kProve},
    {.where = 0x41926c, .name = "delete a store", .run = [](Call& c) { delete_store(ptr<const char>(c.r.eax)); }, .prologue = 5, .result = 0, .outputs = blocks,
     .vary_call = [](Random& r, Call& c) {
         situation(r, c);
         const Store* s = first_used().get();
         for (uint32_t skip = r() % 16; skip && s->next; --skip) s = s->next.get();
         c.r.eax = text(ptr<const char>(s->name));
     }, .variations = 1000, .prove = kProve},
};
} // namespace
std::span<const Function> store_functions() { return kFunctions; }
} // namespace ijh::port::medium
