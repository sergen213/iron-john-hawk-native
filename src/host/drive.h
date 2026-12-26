#pragma once
// How names of the game lead to files (files.cpp). Relative names have backslashes, no leading or trailing one, and are in UTF-8.
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace ijh::host {
bool normalise(std::string_view name, std::string& relative);                 // false: on another drive or above the game's folder
bool own_slot(const std::string& relative);                                   // in a saved game of the player, which replaces the disc's as a whole
std::optional<std::filesystem::path> existing(const std::string& relative);
std::optional<std::filesystem::path> writable(const std::string& relative);   // in the overlay; makes parents that exist in the merged view
} // namespace ijh::host
