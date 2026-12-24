#pragma once
// What the player can do, and which keys and controller buttons do it. Settings::keys and Settings::buttons hold only what
// differs from the defaults: action -> names separated by '|'. An empty entry switches the action off.
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include "core/config.h"

namespace ijh::input {
struct ActionInfo { std::string id; const char* label; std::vector<std::string> default_keys, default_buttons; };
std::span<const ActionInfo> actions();

// Actions of the level and of the inventory may share a key: only one of the two is open at a time.
enum Place : unsigned { kLevel = 1, kInventory = 2 };
unsigned places(std::string_view action);                   // where it works; 0 for unknown names
int code_of(std::string_view action);                       // the original's key for it (keys.h); -1 for unknown names

std::vector<std::string> split_names(std::string_view joined);
std::vector<std::string> names_of(const std::map<std::string, std::string>& settings, const ActionInfo&, bool buttons);
bool valid_name(std::string_view name, bool button);

struct Conflict { std::string name; bool button; const ActionInfo *first, *second; };
std::vector<Conflict> conflicts(const Settings&);           // one key or button for two actions of the same place
} // namespace ijh::input
