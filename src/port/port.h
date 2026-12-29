#pragma once
// The game as native source, function by function like the original (docs/port-status.md). For the proof in ijh-reference both versions of a function
// run from the same state, and everything the program can write is compared afterwards.
#include <array>
#include <iterator>
#include <cstdint>
#include <random>
#include <span>
#include <string>
#include <vector>
#include "runtime/guest.h"

namespace ijh::port {
// The comparison is built only into ijh-reference (IJH_REFERENCE). In the finished program the lists forget what they are given for it, so that nothing refers to
// its code, which is not there.
#ifdef IJH_REFERENCE
constexpr bool kReference = true;
template <class T> using Compared = T;
#else
constexpr bool kReference = false;
struct Forgotten { constexpr Forgotten() = default; constexpr Forgotten(const auto&) {} };
template <class T> using Compared = Forgotten;
#endif

struct Function {
    guest::addr where;                    // of the original
    const char* name;
    guest::Handler run;                   // takes registers and stack arguments as the original does, and leaves its result
    uint8_t prologue = 0;                   // whole instructions, at least 5 bytes, without relative jumps
    uint8_t stack_arguments = 0;          // of 4 bytes
    bool callee_pops = false;
    uint32_t result = ~0u;                // the bits of eax that callers may use; 0: none
    // Memory outside the program's data that the function writes, usually on its caller's stack.
    struct Output { guest::addr where = 0; uint32_t bytes = 0; };
    Compared<Output (*)(const guest::Call&)> output{};
    // The same for several places, also on the heap. Blocks that it allocates are compared without being named here.
    Compared<void (*)(const guest::Call&, std::vector<Output>&)> outputs{};
    // Changes the state and the registers to another valid situation, so that branches are compared which play rarely reaches.
    Compared<void (*)(std::mt19937&, guest::Regs&)> vary{};
    Compared<void (*)(std::mt19937&, guest::Call&)> vary_call{};   // the same, if arguments on the stack change too
    int variations = 5000;
    // For functions that play may never call: sets registers and arguments so that `vary` can do the rest. The harness then calls them
    // once in the first pictures of a level. `memory` is 64 bytes for what pointers lead to.
    Compared<void (*)(guest::Call&, guest::addr memory)> probe{};
    // Instead of the usual comparison, for functions that keep their data in structures of our own: runs both, returns
    // whether they agree, and leaves what the original has made.
    Compared<bool (*)(guest::Call&, guest::addr original)> prove{};
    // For a result that depends on memory the original never sets: whether what it has left is one of the possible results for the
    // situation in the call. Such cases are counted on their own.
    Compared<bool (*)(const guest::Call& entry, uint32_t result)> by_chance{};
    // For functions whose effects cannot be taken back, such as a step of the whole game: they run once, ours, and are compared only in made-up situations.
    bool only_trials = false;
    bool stops_clock = false;             // for the comparison, because the function notes the time; it must not wait for the clock
    bool plays_sounds = false;            // for the comparison: the voices of the sound library are put back as well
    guest::addr shown_by = 0;             // the function whose comparison proves this one, when it has no result of its own
};
// What install() takes of each function.
#ifdef IJH_REFERENCE
using Listed = Function;
#else
struct Listed {
    guest::addr where;
    const char* name;
    guest::Handler run;
    constexpr Listed() = default;
    constexpr Listed(const Function& f) : where(f.where), name(f.name), run(f.run) {}
};
#endif
using Functions = std::span<const Listed>;
// `static`, because GCC 14 otherwise shares `own` between files, although each `All` belongs to one file; the linker then keeps only one list of several.
template <const auto& All> static Functions listed() {
    static constexpr auto own = [] { std::array<Listed, std::size(All)> a{}; for (size_t n = 0; n < a.size(); ++n) a[n] = All[n]; return a; }();
    return own;
}
// One list per subsystem.
Functions areas();
Functions camera();
Functions collision();
Functions drawing();
Functions levels();
Functions light();
Functions media();
Functions physics();
Functions resources();
Functions screens();
Functions scripts();
Functions search();

// Gives the finished program its functions, each at the address of the original's, and the data that they begin with. False: see the log.
bool install_own();

#ifdef IJH_REFERENCE
// While this exists, rewritten functions that are called do their own work only: for `prove`, which runs ours before the original.
class Rehearsal {
public:
    Rehearsal();
    ~Rehearsal();
private:
    int before_;
};
bool rehearsing();

enum class Mode { Native, Compare };
void install(Mode);                       // after the program is mapped and before it starts, ahead of all other hooks
struct Result { std::string name; guest::addr where, shown_by; uint64_t calls, compared, different, by_chance; };
std::vector<Result> results();            // any thread
bool written_by_others(guest::addr);      // whether other threads of the program write there at any time
guest::addr original_of(guest::addr where); // code that runs the original of a hooked function; 0: it is not hooked
#else
struct Rehearsal {};
constexpr bool rehearsing() { return false; }
#endif
} // namespace ijh::port
