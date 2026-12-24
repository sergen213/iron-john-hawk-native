# Controls: keyboard and mouse

Without any assignment every key and mouse button reaches the program exactly as in the original. The controller is described in
[controller-support.md](controller-support.md).

## In a level

| Action | Name in the settings | Original keys |
|---|---|---|
| Walk forward | `forward` | W, Up, right mouse button |
| Walk backward | `back` | S, Down |
| Turn left / right | `turn_left`, `turn_right` | Left / Right; the mouse, moved sideways |
| Roll to the left / right, the way to dodge | `roll_left`, `roll_right` | A, End / D, PageDown |
| Run (hold) | `run` | Left Shift, Right Shift |
| Always run on or off; Shift then means walking | `always_run` | CapsLock |
| Shoot | `shoot` | Left Ctrl, Right Ctrl, Insert, left mouse button |
| Jump, continue after loading | `jump` | Space, PageUp |
| Look around: hold it, and the keys for walking move the view | `look` | L |
| Quick items 1 to 4 | `quick1` to `quick4` | F1 to F4 |
| Inventory | `inventory` | I |
| Menu, the same as the inventory; back | `menu` | Escape |
| Help on or off | `help` | H |
| CD track 1 to 9; music off | none | Alt+1 to Alt+9; Alt+0 |

Jumping while walking forward also climbs.

## In the inventory

Level and inventory have assignments of their own, so one key can serve both.

| Action | Name in the settings | Original keys |
|---|---|---|
| Item to the left / right | `item_left`, `item_right` | Left / Right |
| Use | `item_use` | U |
| Equip: swaps the marked item with the slot above it | `item_equip` | E, Up, Down |
| Discard | `item_discard` | D |
| Load / save a game | `inventory_load`, `inventory_save` | L / S |
| Options | `inventory_options` | O |
| End the game. The original does not ask first. | `inventory_quit` | Q |
| Close | `inventory_close`, `inventory`, `menu` | none, I, Escape |
| Help | `help` | H |

The mouse works on everything. Its pointer moves as fast as that of the desktop, with the same acceleration. The coffin scroll closes with Space or Enter.

## In menus and dialogs

These keys are fixed, because names are typed here.

| Key | Effect |
|---|---|
| Up, Down | Previous or next entry |
| Enter | Press the button; in a list of saved games start and finish typing. On the options page: OK, wherever the marker is |
| Left, Right | Move a slider |
| Space | Switch on or off |
| Escape | Cancel; ends typing without a change |
| N, L, O, C, Q | Entries of the main menu |
| 1 to 6 | Saved games on the page for loading |

Space, Enter or Escape ends a film. An empty name is saved as "Iron John Saved Game".

## Keys of ijh-native

| Key | Effect |
|---|---|
| F10 | Performance display |
| F11, Alt+Enter | Full screen or window |
| F12 | Screenshot |

These three function keys and Alt+Enter never reach the game and cannot be assigned.

## Assigning keys

The launcher does it on the page Controls. In the file `config.ini` it looks like this:

```ini
[keys]
jump = J|Mouse Middle
always_run =
[input]
mouse_sensitivity = 1.5
```

- Names are those of SDL for a US keyboard, for example `W`, `Left Ctrl`, `Keypad 8`, separated by `|`. They mean a position on the
  keyboard, as in the original. Mouse: `Mouse Left`, `Mouse Right`, `Mouse Middle`, `Mouse 4`, `Mouse 5`, `Wheel Up`, `Wheel Down`.
- A key keeps its original meaning until another action takes it. In the example Space still jumps. An empty entry switches the
  action's own keys off.
- One key for two actions of the same screen is a conflict. The launcher shows it and the log names it; the later action in the tables
  above wins.
- Unknown names are reported in the log and ignored.

## How keys reach the program

The program receives keys through DirectInput and looks at them once per step of 69 ms. It forgets a key that is pressed and released
within one step. We hold back the release until the program has seen the key, for at most 250 ms. Longer presses are passed on at once.
When the window loses the focus, all keys are released. A key that is held while a screen opens or closes is released with the code it was
pressed with, whatever it would mean on the new screen.
