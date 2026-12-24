#pragma once
// Names of keys and controller buttons: those of SDL are stored, words the user knows are shown.
#include <QString>
#include <string>
#include "input/controls.h"

class QKeyEvent;
namespace ijh::launcher {
QString sdl_key_name(const QKeyEvent&);          // empty for keys without a usable name
QString key_label(const std::string& sdl_name);
QString button_label(const std::string& sdl_name, input::Family = input::Family::Xbox); // "a", "dpup", "-leftx", ...

QString action_label(const char* label);          // of input::ActionInfo, translated
} // namespace ijh::launcher
