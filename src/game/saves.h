#pragma once
// Saved games: safe writing, backups, automatic saves and starting in a saved game. The program's own routines read and write
// all states of the game; see docs/save-compatibility.md and docs/checkpoint-system.md.
#include <filesystem>
#include <string>
#include <vector>

namespace ijh::host { class Application; }
namespace ijh::game {
struct SaveOptions {
    std::filesystem::path save_dir, backup_dir;
    int autosaves = 0;                                      // see Settings; 0 also keeps the original load dialog
    int load_slot = -1;                                     // start in this saved game; -1: intro and main menu
};
// After host::install and mapping the program. Fails when load_slot cannot be read.
bool install_saves(const SaveOptions&, host::Application&, std::string& error);

// The part that only knows files. `root` is the folder SAVE.
namespace saves {
constexpr int player_slots = 6;                             // 0 to 5, all that the program's dialogs show
constexpr int first_automatic = 100, max_automatic = 20;
constexpr size_t kept_backups = 10;
constexpr const char* staging_folder = ".saving";           // in the save folder; exists only while a game is being saved

std::string slot_name(int number);                          // 00003
std::string automatic_name(int level);                      // Auto 101 South Beach
std::vector<int> automatic_slots(const std::filesystem::path& root); // newest first
int next_automatic(const std::vector<int>& newest_first, int count);  // the slot for the next one: a free one, or the oldest that is kept

// Empty when the folder holds a complete saved game with every file of level_files, else the reason.
std::string find_damage(const std::filesystem::path& slot, const std::filesystem::path& level_files);
// Puts a finished folder in the place of a slot. Whenever this is interrupted, the slot holds the old or the new one.
bool replace_slot(const std::filesystem::path& finished, const std::filesystem::path& slot, std::string& error);
// Keeps all slots of the player as <backup_dir>/<time>-save-auto/SAVE and forgets the oldest of these folders.
bool back_up(const std::filesystem::path& root, const std::filesystem::path& backup_dir, std::string& error);
// Clears up after a killed process.
void recover(const std::filesystem::path& save_dir);
} // namespace saves
} // namespace ijh::game
