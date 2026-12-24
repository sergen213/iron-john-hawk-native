#pragma once
// What the input needs to know about the running game, read from its memory. Addresses are those of the disc's IJWIN.EXE.
// Everything here only reads; the values are single words that the program writes whole.
#include "input/keys.h"

namespace ijh::input {
enum class Screen { Level, Inventory, Dialog, Page /* film, help, a picture to read */ };
enum class Widget { Other, Button, Slider, Switch, Text };
struct GameView {
    Screen screen = Screen::Level;
    // Dialog: the program's own menus and the pages for loading, saving and options
    Widget widget = Widget::Other;
    int entry = 0;                                          // the marked one; the title is 0
    bool typing = false;
    int text_length = 0;                                    // of a text entry
    // Level
    int direction = 0;                                      // of the hero, 0 to 15, clockwise
    int turn_unit = 0, turn_rest = 0;                       // mouse motion that turns him by one, and what is left over of it
    int health = 0, weapon = 0, rounds = 0;                 // rounds: for the weapon in his hand
};
void install_probe();                                       // after the program is mapped, before it starts
GameView look_at_game();                                    // any thread; an empty level while nothing runs
bool game_has_seen(Code, bool down);
} // namespace ijh::input
