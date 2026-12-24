#include "launcher/keys.h"
#include <QCoreApplication>
#include <QKeyEvent>
#include <map>

namespace ijh::launcher {
namespace {
struct T { Q_DECLARE_TR_FUNCTIONS(KeyNames) };
struct Named { int key; const char* name; };
constexpr Named kNamed[] = {
    {Qt::Key_Space, "Space"}, {Qt::Key_Return, "Return"}, {Qt::Key_Escape, "Escape"}, {Qt::Key_Backspace, "Backspace"}, {Qt::Key_Tab, "Tab"}, {Qt::Key_Backtab, "Tab"},
    {Qt::Key_Up, "Up"}, {Qt::Key_Down, "Down"}, {Qt::Key_Left, "Left"}, {Qt::Key_Right, "Right"}, {Qt::Key_Insert, "Insert"}, {Qt::Key_Delete, "Delete"},
    {Qt::Key_Home, "Home"}, {Qt::Key_End, "End"}, {Qt::Key_PageUp, "PageUp"}, {Qt::Key_PageDown, "PageDown"}, {Qt::Key_CapsLock, "CapsLock"},
    {Qt::Key_Pause, "Pause"}, {Qt::Key_ScrollLock, "ScrollLock"}, {Qt::Key_Menu, "Application"},
};
// The game counts keys by position and names them as on a US keyboard, so the Linux key code decides where there is one.
constexpr Named kTwins[] = {
    {29, "Left Ctrl"}, {97, "Right Ctrl"}, {42, "Left Shift"}, {54, "Right Shift"}, {56, "Left Alt"}, {100, "Right Alt"}, {125, "Left GUI"}, {126, "Right GUI"},
    {71, "Keypad 7"}, {72, "Keypad 8"}, {73, "Keypad 9"}, {74, "Keypad -"}, {75, "Keypad 4"}, {76, "Keypad 5"}, {77, "Keypad 6"}, {78, "Keypad +"},
    {79, "Keypad 1"}, {80, "Keypad 2"}, {81, "Keypad 3"}, {82, "Keypad 0"}, {83, "Keypad ."}, {96, "Keypad Enter"}, {55, "Keypad *"}, {98, "Keypad /"},
};
struct Line { int first; std::string_view keys; };
constexpr Line kLines[] = {{2, "1234567890-="}, {16, "QWERTYUIOP[]"}, {30, "ASDFGHJKL;'`"}, {43, "\\ZXCVBNM,./"}};
} // namespace

QString sdl_key_name(const QKeyEvent& e) {
    // X11 and Wayland both report the Linux code plus 8.
    if (const int code = int(e.nativeScanCode()) - 8; code > 0) {
        for (const auto& t : kTwins) if (t.key == code) return t.name;
        for (const auto& line : kLines)
            if (code >= line.first && size_t(code - line.first) < line.keys.size()) return QString(QLatin1Char(line.keys[size_t(code - line.first)]));
    }
    switch (e.key()) { // without a scan code, for example from an on-screen keyboard
    case Qt::Key_Control: return "Left Ctrl";
    case Qt::Key_Shift: return "Left Shift";
    case Qt::Key_Alt: return "Left Alt";
    default: break;
    }
    if (e.modifiers() & Qt::KeypadModifier && e.key() >= Qt::Key_0 && e.key() <= Qt::Key_9) return QString("Keypad %1").arg(e.key() - Qt::Key_0);
    for (const auto& n : kNamed) if (n.key == e.key()) return n.name;
    if (e.key() >= Qt::Key_F1 && e.key() <= Qt::Key_F24) return QString("F%1").arg(e.key() - Qt::Key_F1 + 1);
    if (e.key() > 0x20 && e.key() < 0x250 && e.key() != '|') return QString(QChar(e.key()));
    return {};
}

QString key_label(const std::string& name) {
    static const std::map<std::string, const char*> words = {
        {"Space", QT_TRANSLATE_NOOP("KeyNames", "Space")}, {"Return", QT_TRANSLATE_NOOP("KeyNames", "Enter")}, {"Escape", QT_TRANSLATE_NOOP("KeyNames", "Esc")},
        {"Backspace", QT_TRANSLATE_NOOP("KeyNames", "Backspace")}, {"Insert", QT_TRANSLATE_NOOP("KeyNames", "Insert")}, {"Delete", QT_TRANSLATE_NOOP("KeyNames", "Delete")},
        {"Home", QT_TRANSLATE_NOOP("KeyNames", "Home")}, {"End", QT_TRANSLATE_NOOP("KeyNames", "End")}, {"PageUp", QT_TRANSLATE_NOOP("KeyNames", "Page up")}, {"PageDown", QT_TRANSLATE_NOOP("KeyNames", "Page down")},
        {"Left Ctrl", QT_TRANSLATE_NOOP("KeyNames", "Left Ctrl")}, {"Right Ctrl", QT_TRANSLATE_NOOP("KeyNames", "Right Ctrl")}, {"Left Shift", QT_TRANSLATE_NOOP("KeyNames", "Left Shift")},
        {"Right Shift", QT_TRANSLATE_NOOP("KeyNames", "Right Shift")}, {"Left Alt", QT_TRANSLATE_NOOP("KeyNames", "Left Alt")}, {"Right Alt", QT_TRANSLATE_NOOP("KeyNames", "Right Alt")},
        {"Mouse Left", QT_TRANSLATE_NOOP("KeyNames", "Left mouse button")}, {"Mouse Right", QT_TRANSLATE_NOOP("KeyNames", "Right mouse button")}, {"Mouse Middle", QT_TRANSLATE_NOOP("KeyNames", "Middle mouse button")},
        {"Mouse 4", QT_TRANSLATE_NOOP("KeyNames", "Mouse button 4")}, {"Mouse 5", QT_TRANSLATE_NOOP("KeyNames", "Mouse button 5")}, {"Wheel Up", QT_TRANSLATE_NOOP("KeyNames", "Wheel up")}, {"Wheel Down", QT_TRANSLATE_NOOP("KeyNames", "Wheel down")},
        {"CapsLock", QT_TRANSLATE_NOOP("KeyNames", "Caps Lock")}, {"Keypad Enter", QT_TRANSLATE_NOOP("KeyNames", "Keypad Enter")},
    };
    static const std::map<std::string, const char*> arrows = {{"Up", "↑"}, {"Down", "↓"}, {"Left", "←"}, {"Right", "→"}};
    if (const auto a = arrows.find(name); a != arrows.end()) return QString::fromUtf8(a->second);
    if (const auto w = words.find(name); w != words.end()) return T::tr(w->second);
    if (name.starts_with("Keypad ")) return T::tr("Keypad %1").arg(QString::fromStdString(name.substr(7)));
    return QString::fromStdString(name);
}

QString button_label(const std::string& name, input::Family family) {
    static const std::map<std::string, const char*> words = {
        {"leftstick", QT_TRANSLATE_NOOP("KeyNames", "Press left stick")}, {"rightstick", QT_TRANSLATE_NOOP("KeyNames", "Press right stick")},
        {"dpup", QT_TRANSLATE_NOOP("KeyNames", "D-pad ↑")}, {"dpdown", QT_TRANSLATE_NOOP("KeyNames", "D-pad ↓")}, {"dpleft", QT_TRANSLATE_NOOP("KeyNames", "D-pad ←")}, {"dpright", QT_TRANSLATE_NOOP("KeyNames", "D-pad →")},
        {"-lefty", QT_TRANSLATE_NOOP("KeyNames", "Left stick ↑")}, {"+lefty", QT_TRANSLATE_NOOP("KeyNames", "Left stick ↓")}, {"-leftx", QT_TRANSLATE_NOOP("KeyNames", "Left stick ←")}, {"+leftx", QT_TRANSLATE_NOOP("KeyNames", "Left stick →")},
        {"-righty", QT_TRANSLATE_NOOP("KeyNames", "Right stick ↑")}, {"+righty", QT_TRANSLATE_NOOP("KeyNames", "Right stick ↓")}, {"-rightx", QT_TRANSLATE_NOOP("KeyNames", "Right stick ←")}, {"+rightx", QT_TRANSLATE_NOOP("KeyNames", "Right stick →")},
    };
    if (const auto w = words.find(name); w != words.end()) return T::tr(w->second);
    return QString::fromStdString(input::control_text(name, family));
}

// The words of src/input/actions.cpp, listed for the translation tools.
[[maybe_unused]] constexpr const char* kActions[] = {
    QT_TRANSLATE_NOOP("Actions", "Walk forward"),
    QT_TRANSLATE_NOOP("Actions", "Walk backward"),
    QT_TRANSLATE_NOOP("Actions", "Turn left"),
    QT_TRANSLATE_NOOP("Actions", "Turn right"),
    QT_TRANSLATE_NOOP("Actions", "Roll to the left"),
    QT_TRANSLATE_NOOP("Actions", "Roll to the right"),
    QT_TRANSLATE_NOOP("Actions", "Run (hold)"),
    QT_TRANSLATE_NOOP("Actions", "Always run on or off"),
    QT_TRANSLATE_NOOP("Actions", "Shoot"),
    QT_TRANSLATE_NOOP("Actions", "Jump, continue"),
    QT_TRANSLATE_NOOP("Actions", "Look around (hold and move)"),
    QT_TRANSLATE_NOOP("Actions", "Quick items (hold and press the D-pad)"),
    QT_TRANSLATE_NOOP("Actions", "Quick item 1"),
    QT_TRANSLATE_NOOP("Actions", "Quick item 2"),
    QT_TRANSLATE_NOOP("Actions", "Quick item 3"),
    QT_TRANSLATE_NOOP("Actions", "Quick item 4"),
    QT_TRANSLATE_NOOP("Actions", "Inventory"),
    QT_TRANSLATE_NOOP("Actions", "Menu, back"),
    QT_TRANSLATE_NOOP("Actions", "Help"),
    QT_TRANSLATE_NOOP("Actions", "Inventory: item to the left"),
    QT_TRANSLATE_NOOP("Actions", "Inventory: item to the right"),
    QT_TRANSLATE_NOOP("Actions", "Inventory: use"),
    QT_TRANSLATE_NOOP("Actions", "Inventory: equip"),
    QT_TRANSLATE_NOOP("Actions", "Inventory: discard"),
    QT_TRANSLATE_NOOP("Actions", "Inventory: close"),
    QT_TRANSLATE_NOOP("Actions", "Inventory: load a game"),
    QT_TRANSLATE_NOOP("Actions", "Inventory: save the game"),
    QT_TRANSLATE_NOOP("Actions", "Inventory: options"),
    QT_TRANSLATE_NOOP("Actions", "Inventory: end the game"),
};
QString action_label(const char* label) { return QCoreApplication::translate("Actions", label); }
} // namespace ijh::launcher
