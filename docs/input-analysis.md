# Input

What the original expects. How to play: [controls.md](controls.md) and [controller-support.md](controller-support.md).

## Devices of the original

| Device | How it is read | Address |
|---|---|---|
| Keyboard | DirectInput with a buffer of 16 events. A thread of its own collects them; once per step they change a table with one byte per key | `0x40a8f0`, `0x40a3a0`, `0x40add4` |
| Mouse | DirectInput, movement since the last look, two buttons, once per step | `0x40bd8c` |
| Joystick | DirectInput, two axes, two buttons, once per step | `0x43227c` |

The scripts see the table, not the events. A key that is pressed and released within one step of 69 ms is therefore lost, and the time inside of a step does not count.

## What the hero's script makes of it

- Walking, turning, rolling, running, jumping and shooting are yes or no in each step. There is no "slowly".
- Turning goes in 16 directions, one per step with a key.
- The mouse turns by its sideways movement: 10 to 260 counts for one direction, depending on `MouseSensitivity` in the options. The rest is kept for the next step. At most 8 directions per step.
- A joystick counts as a key when its value is above 100 in one direction.
- Up and down on the mouse matter only while climbing.
- In menus one count moves the pointer by one pixel of the 640x400 picture. `MouseSensitivity` has no effect there.

The keys are fixed in the scripts. The original has no way to change them.

## Our version

| Part | File |
|---|---|
| What the game reads once per step | `src/port/media_keyboard.cpp`, `src/host/input.cpp` |
| Actions, assignments, controllers | `src/input` |
| Which screen is open, state of the hero | `src/input/game_view.cpp` |

- In levels the game gets the plain counts, whatever the size of the window. In menus it gets the movement of the desktop's pointer, divided by the enlargement
  of the picture.
- In the enhanced picture the pointer is not drawn by the game but by the window (`scene::take_pointer`), at the rate of the monitor and at the place it will
  have after the next look at the mouse. The game itself draws the inventory only 14 times a second.
- The window gets events from SDL and hands on the key codes of the original. Assignments and controllers are translated into such codes and into mouse movements; the game does not notice.
- A short press is held until the game has seen it, at most 250 ms.
- The joystick is reported as missing. A controller reaches more as keys, and it works in menus, which never knew the joystick.
- When the window loses the focus, all keys are released. The game is not told, because it would give up its devices and stop, while its clock runs on.

## Delay

| Part | Time |
|---|---|
| Until the next step looks at the keys | 0 to 69 ms, as in the original |
| Until the reaction is seen | one more step in the original: input is read first, but the simulation follows the drawing |
| Enhanced | 69 ms more, because of the interpolation |

These are worked out from the order of the loop, not measured.

## Checked

`tests/input`: 23 unit tests, and a run from the intro to the end of the program with a virtual gamepad only: PASS. Real controllers: UNVERIFIED.
