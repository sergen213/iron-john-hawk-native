#pragma once
// Enlarges everything an installation can show and fills the cache, so that the game finds it ready.
#include "core/paths.h"
#include "enhance/cache.h"
#include <atomic>
#include <functional>
#include <span>

namespace ijh::enhance {
struct GenerateResult {
    size_t made = 0, present = 0, failed = 0;
    bool cancelled = false;
    std::string error;       // empty unless it had to give up
};
// Called on the calling thread, `done` never goes back. Return false to stop; everything finished stays, and the next run goes on there.
using Progress = std::function<bool(size_t done, size_t total, const std::string& text)>;
// threads 0: all of the processor.
GenerateResult generate(const std::filesystem::path& game_dir, const Settings&, const Cache&, const Progress&, int threads = 0);

// --generate-enhancements, --rebuild-enhancement-cache, --clear-enhancement-cache; also --threads N. Prints "progress <done> <total> <text>".
// Returns the exit status: 0 done, 1 error, 2 wrong arguments, 130 stopped by SIGINT or SIGTERM.
int run_cli(std::span<const std::string> args, const Settings&, const Paths&);
bool is_command(std::string_view argument); // one of the three above
} // namespace ijh::enhance
