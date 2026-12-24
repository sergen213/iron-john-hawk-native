# Controllers

Every gamepad that SDL 3 knows works, among them those for Xbox, PlayStation and Nintendo Switch, and the Steam Deck. Plug it in at any time. The first one
is used; press a button on another one to change over. When it is unplugged its buttons are released, and the next one that is connected
takes over. Keyboard and mouse stay active. `input.controller = 0` switches controllers off.

The original knew a joystick with two buttons. The program is still told that there is none, and gets keys and mouse movements instead.

## In a level

| Control | Name | Effect |
|---|---|---|
| Left stick, D-pad | `-lefty` `+lefty` `-leftx` `+leftx`, `dpup` `dpdown` `dpleft` `dpright` | Walk forward and backward, turn |
| Right stick, sideways | `-rightx` `+rightx` | Turn |
| Right trigger | `righttrigger` | Shoot |
| Left trigger | `lefttrigger` | Run (hold) |
| A | `a` | Jump; continue after loading |
| X, held | `x` | The D-pad uses the quick items: up 1, right 2, down 3, left 4 |
| Y | `y` | Inventory |
| Left / right shoulder | `leftshoulder`, `rightshoulder` | Roll to the left / right |
| Left stick, pressed | `leftstick` | Always run on or off |
| Right stick, pressed and held | `rightstick` | Look around with the left stick or the D-pad |
| Back | `back` | Help |
| Start | `start` | Menu |

A stick that is pushed all the way turns him as fast as a key does. Pushed less, it turns him slower. He never walks faster than with
the keys, also not diagonally.

## In the inventory

| Control | Effect |
|---|---|
| D-pad or left stick, sideways | Choose an item |
| A | Use |
| X, D-pad up or down | Equip |
| Left stick, pressed | Discard |
| Left / right shoulder | Load / save |
| Left trigger | Options |
| Right stick | Moves the pointer. A then clicks, until the D-pad or the left stick is used |
| Right stick, pressed | Clicks |
| B, Y, Start | Close |
| Back | Help |

"End the game" has no button of its own, because the original does not ask first: point at it and press A, or assign `inventory_quit`.

## In menus, dialogs, films and pictures

| Control | Effect |
|---|---|
| D-pad, left stick | Move the marker or a slider; goes on while held |
| A | Press the button, change the switch. On a slider nothing happens |
| B, Start | Cancel |
| Right stick | Pointer, as in the inventory |
| A, B, Start, Back | End a film, close the help or the coffin scroll |

To save without a keyboard, choose a row and press A twice. The first press writes the name "Game 1" to "Game 6" into the row, B brings the old name
back, and the second press saves. The rows are full from the start, because the disc comes with saved games; those stay on the disc.
An on-screen keyboard, such as Steam's, works as well.

## Labels

SDL names buttons by their position.

| Name | Xbox | PlayStation | Switch | Steam Deck |
|---|---|---|---|---|
| `a` (bottom) | A | ✕ | B | A |
| `b` (right) | B | ○ | A | B |
| `x` (left) | X | □ | Y | X |
| `y` (top) | Y | △ | X | Y |
| `leftshoulder`, `rightshoulder` | LB, RB | L1, R1 | L, R | L1, R1 |
| `lefttrigger`, `righttrigger` | LT, RT | L2, R2 | ZL, ZR | L2, R2 |
| `leftstick`, `rightstick` | LS, RS | L3, R3 | press the stick | L3, R3 |
| `back`, `start` | View, Menu | Create, Options | −, + | View, Menu |
| `paddle1`, `paddle3` (right) | P1, P2 | RB paddle, right Fn | right SR, SL | R4, R5 |
| `paddle2`, `paddle4` (left) | P3, P4 | LB paddle, left Fn | left SL, SR | L4, L5 |

## Settings

| Entry in `config.ini` | Default | Meaning |
|---|---|---|
| `input.stick_dead_zone` | 20 | Percent of the way that does nothing. The zone is round, and the rest of the way counts from 0 to 100 percent |
| `input.stick_curve` | 1 | Exponent: above 1 the beginning is gentler, below 1 quicker |
| `input.stick_snap` | on | The left stick has eight directions. A diagonal is like two keys at once. Off: a slight tilt while walking turns him slowly |
| `input.stick_direct` | off | The left stick points where he shall walk on the screen, instead of turning him. He turns by up to 67 degrees per step, as with a quick mouse |
| `input.rumble` | 50 | Percent; 0 is off. He was hit, or he fires a pistol, revolver, shotgun or rocket gun. Only while the controller is in use |

Buttons are assigned like keys (see [controls.md](controls.md)), in the section `[buttons]`, with the names above:

```ini
[buttons]
quick1 = paddle1
shoot = righttrigger|rightshoulder
```

An entry here replaces the default buttons of the action. Navigation in menus is fixed.

## For developers

`src/input/router.cpp` holds the layouts and needs neither SDL's devices nor the game. `src/input/game_view.cpp` is the only place
that reads the game's memory: which screen is open, the marked entry of a dialog, direction, health and ammunition of the hero. A button
that is down while the screen changes does nothing until it is pressed again.

Test scripts have a virtual gamepad inside the process: `pad plug deck`, `pad button a`, `pad stick left 0 -1 500`; see
`src/input/virtual_pad.h`.
