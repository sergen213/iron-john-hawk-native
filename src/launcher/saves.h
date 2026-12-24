#pragma once
// The game's saves: six slots, each a folder SAVE/0000N with SAVE.SAV and one file for every level the hero has left.
// A slot in the save folder replaces the slot of the same number that came with the game (src/win32/files.cpp).
// Automatic saves are slots of their own from number 100 on, written by src/game in turn. Import, backup and restore
// concern only the six slots of the player.
#include <ctime>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include "formats/png.h"

namespace ijh::launcher::saves {
constexpr int slot_count = 6, first_automatic = 100, automatic_count = 20;

struct Slot {
    int number = 0;                // 0 to 5, or 100 to 119
    std::filesystem::path folder;
    bool own = true;               // false: came with the game and is only read
    std::string problem;           // empty when the saved game can be read
    std::string name, level;       // as typed by the player; the level's folders without numbering, for example "Beach"
    int levels = 0;                // levels with a stored state
    formats::Image thumbnail;
    std::time_t time = 0;
    uint64_t bytes = 0;
    bool automatic() const { return number >= first_automatic; }
};
// The slots the game would show, sorted by number, and then the automatic ones, newest first. game_dir may be empty.
std::vector<Slot> list(const std::filesystem::path& save_dir, const std::filesystem::path& game_dir);
const Slot* newest(const std::vector<Slot>&); // the player's own readable save written last

// The folder that holds the numbered slots: `folder` itself, or SAVE in it. Empty when there are none.
std::filesystem::path find_slots(const std::filesystem::path& folder);

struct Outcome {
    std::string error;             // English, for people; empty on success
    bool game_running = false;     // refused, because the game has the save folder open
    int copied = 0;
    std::vector<int> damaged;      // slots that were left out, as numbers of the source
    std::filesystem::path backup;  // where the state from before is kept
    explicit operator bool() const { return error.empty(); }
};
// True when every slot of the source finds a place without replacing a save of the player.
bool fits(const std::filesystem::path& from, const std::filesystem::path& save_dir);
// Copies the readable slots of another game or save folder, which is only read. They go into free slots; with
// `replace` they take the slots of the same number instead. The present saves are backed up first.
Outcome import(const std::filesystem::path& from, const std::filesystem::path& save_dir, const std::filesystem::path& backups, bool replace);
Outcome backup(const std::filesystem::path& save_dir, const std::filesystem::path& backups);
// Goes back to exactly the saves of a backup; the present ones are backed up first.
Outcome restore(const std::filesystem::path& backup, const std::filesystem::path& save_dir, const std::filesystem::path& backups);

struct Backup { std::filesystem::path folder; std::time_t time = 0; bool automatic = false; int saves = 0; };
std::vector<Backup> list_backups(const std::filesystem::path& backups); // newest first
} // namespace ijh::launcher::saves
