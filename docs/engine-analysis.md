# The original engine

How the original `IJWIN.EXE` works, and where our own additions take part. Our program does the same in its own C++ (`src/port`). Addresses are those of the disc's executable
([executable-versions.md](executable-versions.md)), image base `0x400000`. Statements come from reading the code; the scene check and
the runs with the original ([reference-baseline.md](reference-baseline.md)) confirm parts of them. What is only supposed says so.

## Program

32-bit Windows program of 338 KB, compiled with Watcom C++ (arguments in eax, edx, ebx, ecx, then on the stack). It has two parts:

| Part | Contents |
|---|---|
| Engine, in the executable | resources, map, sprites, light, collision, paths, sound, input, saved games, dialogs of the main menu, script interpreter |
| Game, in scripts | hero, weapons, enemies, inventory, display, doors, scenes, level changes: 166 modules with 760 procedures and 31,312 instructions |

So there is no "enemy code" or "weapon code" to find in the executable. [gameplay-analysis.md](gameplay-analysis.md) describes the scripts,
[resource-formats.md](resource-formats.md) their format and all others.

## Main loop

| Address | What it does |
|---|---|
| `0x403294` | Start: memory, DirectDraw, sound, the 72 Hz clock, keyboard, mouse, joystick, settings |
| `0x4037a8` | Loop of a level: read joystick, mouse and keyboard, then one step of the level (`0x42b11c`) |
| `0x40940c` | Dialogs: main menu, options, load, save |
| `0x409e40` | Credits |
| `0x427bc4` | Films |

One step, `0x42b11c`, in this order:

1. Read the 72 Hz clock (`0x427760`).
2. Bring the CD music up to date (`0x417c88`).
3. Camera (`0x42a910`).
4. Map tiles (`0x42b590`), then objects, shadows and masks (`0x410130`). These only collect runs of pixels; `0x4315e4` and `0x431744` draw them.
5. Make the last row of the picture black.
6. Script event 5 of all objects: they draw the display (`0x410e20`).
7. Show the picture (`0x42e77c`).
8. Simulation (`0x410e58`): collision and movement (`0x417014`), then for each object its sounds, script event 2 and the next frame of its animation.
9. Films, saving, loading and level changes that a script has asked for.
10. Wait until five ticks have passed since 1.

One step is therefore one picture, one simulation step, one frame of every animation and one camera position:
[timing-analysis.md](timing-analysis.md).

## Main data

| Address | Contents |
|---|---|
| `0x47d6e8` | 256 objects of 0x43c bytes; the hero is number 0 |
| `0x4c12e8` | 200 solid and trigger areas of 0x2c4 bytes |
| `0x469570` | 50 light areas, same layout |
| `0x47c6f8` | 32 point lights of 15 bytes |
| `0x471fc4` | types of objects (handles), 0x29d bytes each |
| `0x512428`, `0x512424` | camera x and y, whole pixels |
| `0x50d9e0` | variables shared by all scripts, 16 bits each |

An object, offsets from its start:

| Offset | Type | Meaning |
|---|---|---|
| 0x00 | u32 | in use |
| 0x0C, 0x14, 0x1C | double | position x, y on the floor, z upwards |
| 0x24, 0x2C, 0x34 | double | speed per step |
| 0x3C, 0x44, 0x4C | double | movement in this step: speed plus the movement of the animation frame |
| 0x5A, 0x5C | u16 | radius and height of the body |
| 0x62 | s16 | area it stands on, -1: none |
| 0x6A, 0x70 | u16 | type and animation |
| 0xD4 | s16[100] | script variables `L0` to `L99` |
| 0x208 | u8[3] | brightness worked out for this picture |
| 0x41C | u16 | how strongly shots are drawn to it, 0: cannot be aimed at |

## How our program takes part

- `ijh-native` does not open the executable. The game is rewritten in `src/port`; the original's addresses are the names of our functions
  (`src/runtime/direct.cpp`), and the game's data lie at the original's addresses. `src/host` answers for picture, clock, input, sound, films and files.
  How this came about: [architecture-decisions.md](architecture-decisions.md).
- What the original did not have is kept apart from the game. These modules stand in front of some functions of the game or listen to them:

| Module | Purpose |
|---|---|
| `src/game/timing.cpp` | sleep instead of spinning while the step waits |
| `src/game/view.cpp` | wider picture |
| `src/game/saves.cpp` | safe writing, automatic saves, start in a saved game |
| `src/game/messages.cpp` | the game's messages go to our log |
| `src/scene/capture.cpp` | list of everything that is drawn, for the enhanced picture |
| `src/input/game_view.cpp` | which screen is open, state of the hero |

- The game has its own thread. The window, the graphics API and the input devices belong to our main thread.
- Only `ijh-reference`, the tool for comparisons, maps the executable and runs it (`src/reference`).

## Development leftovers

The scripts contain functions for the developers (invulnerability, extra ammunition, free camera). A script variable switches them on, and the
published game leaves it off. The options `/R FILE` and `/W FILE` of the program replay and record the input step by step; we use both for tests.
