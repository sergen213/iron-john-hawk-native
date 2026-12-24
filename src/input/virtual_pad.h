#pragma once
// A gamepad that exists only inside this process, for test scripts. SDL treats it like any other.
#include <functional>
#include <istream>
#include <string>

namespace ijh::input {
//   plug [xbox|playstation|switch|deck] | unplug
//   button NAME [MS] | hold NAME | let NAME | stick left|right X Y [MS] | trigger left|right VALUE [MS]    values -1 to 1
// `sleep` waits for milliseconds. Returns what went wrong, or nothing.
std::string virtual_pad(std::istream& command, const std::function<void(int)>& sleep);
} // namespace ijh::input
