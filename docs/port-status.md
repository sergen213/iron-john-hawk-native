# State of the native port

The goal is the whole game as our own C++ source, without the original program ([decision 0](architecture-decisions.md)).
**It is not reached: the original `IJWIN.EXE` still runs.** Rewritten functions take the place of original ones inside it.

<!-- counts: scripts/port-status.py -->
| | Functions | Bytes of original code | Share |
|---|---|---|---|
| In scope: the game itself | 487 | 177660 | 100.0 % |
| Rewritten | 9 | 12254 | 6.9 % |
| Proven equal | 9 | 12254 | 6.9 % |
| Still original | 478 | 165406 | 93.1 % |

The 309 functions of the C runtime are not rewritten; our own libraries take their place.

| Address | Function | Source | Comparisons | Different |
|---|---|---|---|---|
| `0x40e20c` | point inside an area | `src/port/collision.cpp` | 8248 | 0 |
| `0x40fa94` | light palette | `src/port/light.cpp` | 5338 | 0 |
| `0x41554c` | contact with an area | `src/port/collision.cpp` | 23616 | 0 |
| `0x4163d8` | meet an area | `src/port/physics.cpp` | 2138 | 0 |
| `0x4164c0` | contact of two objects | `src/port/collision.cpp` | 8325 | 0 |
| `0x416ab0` | meet an object | `src/port/physics.cpp` | 1118 | 0 |
| `0x416cc4` | look for the next contact | `src/port/physics.cpp` | 2172 | 0 |
| `0x417014` | step of all objects | `src/port/physics.cpp` | 5139 | 0 |
| `0x42a910` | camera | `src/port/camera.cpp` | 5140 | 0 |
<!-- end of counts -->

## How a function is proven

`IJH_PORT=compare` runs both versions of a function from the same state and then compares everything the program can write, about 860 KB,
and the result. At the first call it also tries up to 5000 varied situations, so that branches are compared which play rarely reaches. A
difference, or a run without any comparison, makes the program end with an error. While the original runs for a comparison, everything it calls is
original too; rewritten parts of it are compared by themselves on the way. `IJH_PORT=original` switches all rewritten functions off.

Not compared: memory that other threads of the program write at any time (listed in `src/port/port.cpp`), the stack, and what a function writes to
the heap. Functions that write to the heap need a comparison of their own.

Besides that, a recording of input is played twice in each level, with original and with native functions, and the state of all objects is compared
after every step. With the functions below: 22 of 22 levels equal, 26 to 1704 steps each, 10587 in total. The short ones end early because the hero dies.

## What we know about the original's arithmetic

- It calculates with 53-bit precision, so `double` gives the same results as its x87 code.
- It turns numbers into whole ones by cutting off the fraction.

## Order of work

1. Functions that need few others: camera, light, physics. **Done.**
2. Drawing. `src/scene/replay.cpp` already draws the same pictures in our own code, but only for the check.
3. Resources: archives, pictures, animations, levels. `src/formats` can read all of them already.
4. Script interpreter, with 215 functions below it.
5. Dialogs, display, saved games, films, sound and input.
6. Data into structures of our own, then a start without the original program.
