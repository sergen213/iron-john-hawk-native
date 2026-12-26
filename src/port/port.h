#pragma once
// The game rewritten as native source, one function of the original at a time, until none of the original is left
// (docs/port-status.md). A rewritten function takes the place of the original one in the running game. For the proof both
// run from the same state, and everything the program can write is compared afterwards.
#include <cstdint>
#include <random>
#include <span>
#include <string>
#include <vector>
#include "runtime/guest.h"

namespace ijh::port {
struct Function {
    guest::addr where;                    // of the original
    const char* name;
    guest::Handler run;                   // takes registers and stack arguments as the original does, and leaves its result
    uint8_t prologue;                     // whole instructions, at least 5 bytes, without relative jumps
    uint8_t stack_arguments = 0;          // of 4 bytes
    bool callee_pops = false;
    uint32_t result = ~0u;                // the bits of eax that callers may use; 0: none
    // Memory outside the program's data that the function writes, usually on its caller's stack.
    struct Output { guest::addr where = 0; uint32_t bytes = 0; };
    Output (*output)(const guest::Call&) = nullptr;
    // The same for several places, also on the heap. Blocks that it allocates are compared without being named here.
    void (*outputs)(const guest::Call&, std::vector<Output>&) = nullptr;
    // Changes the state and the registers to another valid situation, so that branches are compared which play rarely reaches.
    void (*vary)(std::mt19937&, guest::Regs&) = nullptr;
    void (*vary_call)(std::mt19937&, guest::Call&) = nullptr;   // the same, if arguments on the stack change too
    int variations = 5000;
    // For functions that play may never call: sets registers and arguments so that `vary` can do the rest. The harness then calls them
    // once in the first pictures of a level. `memory` is 64 bytes for what pointers lead to.
    void (*probe)(guest::Call&, guest::addr memory) = nullptr;
    // Instead of the usual comparison, for functions that keep their data in structures of our own: runs both, returns
    // whether they agree, and leaves what the original has made.
    bool (*prove)(guest::Call&, guest::addr original) = nullptr;
    // For a result that depends on memory the original never sets: whether what it has left is one of the possible results for the
    // situation in the call. Such cases are counted on their own.
    bool (*by_chance)(const guest::Call& entry, uint32_t result) = nullptr;
    // For functions whose effects cannot be taken back, such as a step of the whole game: they run once, ours, and are compared only in made-up situations.
    bool only_trials = false;
    bool stops_clock = false;             // for the comparison, because the function notes the time; it must not wait for the clock
    bool plays_sounds = false;            // for the comparison: the voices of the sound library are put back as well
    guest::addr shown_by = 0;             // the function whose comparison proves this one, when it has no result of its own
};
// One list per subsystem.
std::span<const Function> areas();
std::span<const Function> camera();
std::span<const Function> collision();
std::span<const Function> drawing();
std::span<const Function> levels();
std::span<const Function> light();
std::span<const Function> media();
std::span<const Function> physics();
std::span<const Function> resources();
std::span<const Function> screens();
std::span<const Function> scripts();
std::span<const Function> search();

// Original is only the reference for comparisons: without our drawing there is no enhanced look and no scene check.
enum class Mode { Original, Native, Compare };
// While this exists, rewritten functions that are called do their own work only: for `prove`, which runs ours before the original.
class Rehearsal {
public:
    Rehearsal();
    ~Rehearsal();
private:
    int before_;
};
bool rehearsing();

Mode mode_from_environment();             // IJH_PORT = original, native (default) or compare; IJH_PORT_ONLY = names of lists, with commas between
void install(Mode);                       // after the program is mapped and before it starts, ahead of all other hooks

struct Result { std::string name; guest::addr where, shown_by; uint64_t calls, compared, different, by_chance; };
std::vector<Result> results();            // any thread
bool written_by_others(guest::addr);      // whether other threads of the program write there at any time
guest::addr original_of(guest::addr where); // code that runs the original of a hooked function; 0: it is not hooked
} // namespace ijh::port
