#include "reference/runtime/program.h"
#include "port/resources_journal.h"
#include "port/resources_files.h"
#include <algorithm>
#include <cstring>
#include <deque>
#include <format>
#include <ranges>
#include <utility>
#include <vector>

namespace ijh::port::journal {
using namespace guest;
namespace {
struct Block { addr at; uint32_t bytes; std::vector<uint8_t> contents; };
struct Log {
    std::vector<Block> allocated;
    std::vector<addr> freed;
    std::vector<std::string> notes;
    std::vector<std::function<void()>> undo;
    bool has_freed(addr a) const { return std::ranges::contains(freed, a); }
};
struct Promise { addr at; uint32_t bytes; };
struct Comparison { files::State before, ours; Log log; size_t promised_later = 0; };
struct Trial { files::State files; std::deque<Promise> promised; };
struct Thread {
    std::vector<Log> running;             // of the versions and trials that run now, the innermost last
    std::vector<Comparison> comparisons;
    std::vector<Trial> trials;
    std::deque<Promise> promised;         // the blocks our versions have got, for the originals to get next
    size_t taken = 0;                     // of these, by our version if it runs inside of the original of another comparison
    bool ours = false, as_promised = true;
};
thread_local Thread t;

void take_back(Log& log) { for (auto& undo : log.undo | std::views::reverse) undo(); log.undo.clear(); }
void append(Log& to, Log& from) {
    std::ranges::move(from.allocated, std::back_inserter(to.allocated));
    std::ranges::move(from.freed, std::back_inserter(to.freed));
    std::ranges::move(from.notes, std::back_inserter(to.notes));
    std::ranges::move(from.undo, std::back_inserter(to.undo));
}

// The imports through which original code gets memory.
addr g_read_whole = 0, g_free_sound = 0;
addr global_alloc(uint32_t, uint32_t bytes) { return allocate(bytes); }
uint32_t global_free(addr block) { release(block); return 0; }
addr alloc_sound(uint32_t bytes) { return allocate(bytes); }
void free_sound(addr block) { if (block) release(block, [](addr b) { call(g_free_sound, {b}); }); }
addr read_whole(addr name, addr to) { // AIL_file_read allocates by itself when it is given no place
    const addr from = call(g_read_whole, {name, to});
    if (to || !from || t.running.empty()) return from;
    const uint32_t bytes = uint32_t(alloc_size(from));
    const addr block = allocate(bytes);
    std::memcpy(ptr(block), ptr(from), bytes);
    guest::free(from);
    return block;
}
template <auto F> addr replace(addr import, const char* name) { return std::exchange(ref<addr>(import), stdcall_thunk<F>(name)); }
} // namespace

void install() {
    replace<&global_alloc>(0x43f574, "GlobalAlloc");
    replace<&global_free>(0x43f578, "GlobalFree");
    replace<&alloc_sound>(0x43f428, "AIL_mem_alloc_lock");
    g_free_sound = replace<&free_sound>(0x43f42c, "AIL_mem_free_lock");
    g_read_whole = replace<&read_whole>(0x43f40c, "AIL_file_read");
}

addr allocate(uint32_t bytes) {
    if (t.running.empty()) return alloc(bytes);
    addr at = 0;
    if (t.ours) {
        t.as_promised = t.as_promised && t.taken < t.promised.size() && t.promised[t.taken].bytes == bytes;
        if (t.as_promised) at = t.promised[t.taken++].at;
    } else if (!t.promised.empty() && t.promised.front().bytes == bytes) {
        at = t.promised.front().at;
        t.promised.pop_front();
    }
    if (at) std::memset(ptr(at), 0, bytes);
    else if (!(at = alloc(bytes))) return 0;
    t.running.back().allocated.push_back({at, bytes, {}});
    return at;
}
void release(addr block, void (*really)(addr)) {
    if (!t.running.empty()) t.running.back().freed.push_back(block);
    if (!dry()) really(block);
}
bool dry() { return t.ours || !t.trials.empty(); }
void note(std::string what) { if (!t.running.empty()) t.running.back().notes.push_back(std::move(what)); }
void undo_later(std::function<void()> undo) { t.running.back().undo.push_back(std::move(undo)); }

void begin_ours() {
    t.comparisons.push_back({files::state(), {}, {}, 0});
    t.running.emplace_back();
    t.ours = true; t.taken = 0; t.as_promised = true;
}
void take_back() {
    Comparison& c = t.comparisons.back();
    c.log = std::move(t.running.back());
    t.running.back() = {};
    t.ours = false;
    for (Block& b : c.log.allocated) if (!c.log.has_freed(b.at)) b.contents.assign(ptr<uint8_t>(b.at), ptr<uint8_t>(b.at) + b.bytes);
    c.ours = files::state();
    files::restore(c.before);
    take_back(c.log);
    t.promised.erase(t.promised.begin(), t.promised.begin() + ptrdiff_t(t.taken));
    c.promised_later = t.promised.size();
    for (const Block& b : c.log.allocated | std::views::reverse) t.promised.push_front({b.at, b.bytes});
}
// Objects of the system, such as a surface to draw to: each version has made one of its own.
static bool same_kind(uint32_t a, uint32_t b) {
    const auto is_object = [](uint32_t v) { return v >= 0x10000000 && v < 0x40000000 && v % 16 == 0 && alloc_size(v) == sizeof(ComObject); };
    return is_object(a) && is_object(b) && ref<ComObject>(a).vtable == ref<ComObject>(b).vtable;
}
std::string judge() {
    const Comparison c = std::move(t.comparisons.back());
    t.comparisons.pop_back();
    Log log = std::move(t.running.back());
    t.running.pop_back();
    std::string why = files::difference(c.ours);
    if (log.allocated.size() != c.log.allocated.size()) why += std::format(" allocates {} blocks instead of {}", c.log.allocated.size(), log.allocated.size());
    for (size_t k = 0; k < std::min(log.allocated.size(), c.log.allocated.size()); ++k) {
        const Block &original = log.allocated[k], &ours = c.log.allocated[k];
        if (original.bytes != ours.bytes) { why += std::format(" block {}: {} bytes instead of {}", k, ours.bytes, original.bytes); break; }
        if (log.has_freed(original.at) || ours.contents.empty()) continue;
        const uint8_t* const now = ptr<uint8_t>(original.at);
        for (uint32_t at = 0; at < original.bytes; ++at) {
            if (ours.contents[at] == now[at]) continue;
            const uint32_t word = at & ~3u;
            if (word + 4 <= original.bytes && same_kind(ref<uint32_t>(to_guest(now + word)), [&] { uint32_t v; std::memcpy(&v, &ours.contents[word], 4); return v; }())) { at = word + 3; continue; }
            why += std::format(" block {} of {} bytes, +{:#x}: {:02x} instead of {:02x}", k, ours.bytes, at, ours.contents[at], now[at]);
            break;
        }
    }
    if (log.freed != c.log.freed) why += std::format(" frees {} blocks instead of {}, or others", c.log.freed.size(), log.freed.size());
    if (log.notes != c.log.notes) {
        const auto [ours, theirs] = std::ranges::mismatch(c.log.notes, log.notes);
        why += std::format(" does {} things instead of {}, number {}: {} instead of {}", c.log.notes.size(), log.notes.size(), ours - c.log.notes.begin() + 1,
                           ours == c.log.notes.end() ? "nothing" : *ours, theirs == log.notes.end() ? "nothing" : *theirs);
    }
    while (t.promised.size() > c.promised_later) t.promised.pop_front();
    if (!t.running.empty()) append(t.running.back(), log);
    return why;
}
bool released(addr block) { return t.running.back().has_freed(block); }

void begin_trial() {
    t.trials.push_back({files::state(), std::exchange(t.promised, {})});
    t.running.emplace_back();
}
void end_trial() {
    Log log = std::move(t.running.back());
    t.running.pop_back();
    Trial trial = std::move(t.trials.back());
    t.trials.pop_back();
    files::restore(trial.files);
    take_back(log);
    t.promised = std::move(trial.promised);
    for (const Block& b : log.allocated) guest::free(b.at);
}
} // namespace ijh::port::journal
