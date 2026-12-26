#pragma once
// Replays recorded input against the running game and saves exact guest pictures. One command per line:
//   wait MS | move DX DY (relative, game pixels) | press|release left|right | click [left|right]
//   key NAME [MS] | hold NAME | let NAME (straight to the game) | keyboard NAME [MS] (as if typed: through the window and the key assignment)
//   pad COMMAND (a virtual gamepad, see input/virtual_pad.h) | screen level|inventory|dialog|page TIMEOUT (waits for it)
//   level (wait until one runs, with Space for the loading picture) | steps N (of a running level, 14.4 a second) | ticks N (of the game's 72 Hz clock) | change TIMEOUT | stable MS TIMEOUT | film_end TIMEOUT
//   place X Y Z DIRECTION (0 to 7; puts the hero there; right after "steps" and "wait 30" the game stands still) | shot FILE.png | window FILE.png | mark TEXT | copy GUEST_PATH FILE | wait_exit SECONDS | quit
#include <filesystem>
#include <functional>
#include <string>
#include "app/frame_store.h"

namespace ijh::app {
struct ScriptResult { bool ok = false; std::string error; };
// save_window, when set, additionally receives "window FILE.png" requests (the composed window).
ScriptResult run_script(const std::filesystem::path& file, const std::filesystem::path& output_dir, FrameStore&, const std::function<bool(const std::filesystem::path&)>& save_window);
bool save_picture(const Picture&, const std::filesystem::path&);
} // namespace ijh::app
