#pragma once
// What else the game asks of the system, besides screens_platform.h and media_platform.h. platform_host.cpp has the version of the finished program and
// src/reference/port the one of the program that runs the original for comparison.
#include <cstdint>
#include <string>
#include <vector>
#include "runtime/guest.h"

namespace ijh::port::platform {
struct Entry { std::string name; bool is_folder; };
std::vector<Entry> list(const std::string& pattern);          // in the order of their names
std::string current_folder();                                 // with its drive, "C:\\IronJohn"
uint32_t free_space(char drive);                              // in bytes, at most 4 GB
bool ask_again(guest::addr text);                             // a question with the answers Retry and Cancel; false: Cancel
int read_setting_for_script(guest::addr section, guest::addr key, guest::addr file);         // 0 if it is not there
} // namespace ijh::port::platform
