# Test results

State of 2026-12-24, on CachyOS, Ryzen 7 5700X3D, GTX 1080 Ti, on a machine that was busy with other work.
PASS, FAIL, SKIPPED, BLOCKED (cannot be run here), UNVERIFIED (not run). How to run the tests: [docs/testing.md](docs/testing.md).

## The native port, 2026-12-26

`ijh-native` from a folder without `IJWIN.EXE` and the DLLs; the original runs in `ijh-reference`. How this is done: [docs/port-status.md](docs/port-status.md).

| Test | Result |
|---|---|
| All 566 tests with the game's data, GCC | 565 PASS, 1 SKIPPED (needs the Turkish locale) |
| The 520 tests without the game's data, with address and with undefined-behaviour sanitizers | 519 PASS, 1 SKIPPED, each |
| Build with GCC and Clang, warnings as errors | PASS |
| No EXE or DLL is opened, also when they are there; no 32-bit code segment is asked for (`strace`) | PASS |
| Recorded input in 22 levels: state of all objects after every step equal to the original's | PASS, 22 of 22 |
| 12 of the 35 ways between levels, and there and back again: states equal | PASS; the other 23 UNVERIFIED |
| Menus, options, loading, saving, inventory: 33 pictures equal to the original's | PASS |
| 317 functions compared one by one with the original | PASS; 23 for devices and messages cannot be, 5 for recording the mouse were not reached |
| Eight levels with the undefined-behaviour sanitizer, without its check of alignment, which the original's data do not keep | PASS |
| Import and launcher for a copy without `IJWIN.EXE` | PASS |
| Sound and music by ear; one play from the first level to the end | UNVERIFIED |
| Wine comparison (`scripts/reference/ijhref.py`) with `ijh-reference` | UNVERIFIED since the port |

### The packages of 0.2.0, 2026-12-28

These are the published files. They are built with GCC 14, unlike the tests above.

| Test | Result |
|---|---|
| The 556 tests without a graphics card, GCC and Clang | 555 PASS, 1 SKIPPED (needs the Turkish locale), each |
| The 10 tests with a graphics card, on Mesa's software drivers for Vulkan and OpenGL | 1 PASS, 1 SKIPPED, 8 FAIL for the two reasons known from this driver: an edge differs by 1 of 255, and no vsync with X11 |
| Clean Ubuntu 24.04 without a display: import from CUE and RAR, check, play, start again | PASS |
| Recorded input in 22 levels, without `IJWIN.EXE`: state of all objects after every step equal to the original's | PASS, 22 of 22, up to 12,941 steps |
| An installation and a saved game of 0.1.2 used by 0.2.0: same state and picture after loading | PASS |
| No code of the original, no EXE or DLL and no switch to 32-bit code in the package | PASS |
| On a real graphics card, in a window on a desktop | UNVERIFIED |

The first packages ended at their start, which no other test had shown: GCC 14 had merged the lists of functions of several files. This was corrected before the
release.

The results below are those of version 0.1.2, which runs the original program.

## Without the game

| Test | Result |
|---|---|
| Importer, 48 tests, GCC and Clang, also with address and undefined-behaviour sanitizers | PASS |
| File formats, 34 tests, GCC, and Clang with sanitizers | PASS |
| 780,000 damaged files given to the format readers, with sanitizers | PASS |
| Input, 23 tests, GCC, and Clang with sanitizers | PASS |
| All 555 tests of 0.1.2 in one build with GCC, 545 of them without a graphics card, 10 with one | 554 PASS, 1 SKIPPED (needs the Turkish locale) |
| The 545 tests without a graphics card with Clang | 544 PASS, 1 SKIPPED |
| The tests with a graphics card with Clang | UNVERIFIED on the final code; 9 of 10 passed in an earlier run, the tenth has been corrected since |
| 422 tests with address and undefined-behaviour sanitizers | PASS |

## With the game

| Test | Result |
|---|---|
| Import and full check: CUE, RAR with the image, RAR and folder of the reduced copy, folder of the disc | PASS, 5 of 5 |
| Import from a CD drive | BLOCKED |
| All 1483 entries of the archives read without an error | PASS |
| All 166 script modules turned into text and back: same instructions | PASS |
| `--check-scene`, 22 levels, 640 pixels wide: 3653 of 3653 pictures equal | PASS |
| `--check-scene`, 22 levels in 16:9: 3664 of 3664 pictures equal | PASS |
| Same input recording in 16:10, 16:9 and 32:9, 22 levels, 26 to 1276 steps each: position, class and animation of all objects and the game's own camera equal in every step | PASS |
| From the intro to the end of the program with a virtual gamepad only | PASS |
| Main menu fills the window, and mouse events of the compositor hit QUIT: 16:10, 16:9, 21:9, 32:9, 4:3, 5:4 (`scripts/tests/real-input.sh`) | PASS, 6 of 6 |
| Comparison with the original under Wine 11.23, 28 level scenarios, menu, credits, film, saving: 191 comparisons of pictures, game state and saved games | PASS, 191 of 191 ([docs/reference-baseline.md](docs/reference-baseline.md)) |
| Saved games: 28 tests with the real menus, automatic saves, killed process, full disk, damaged slots | PASS ([docs/save-compatibility.md](docs/save-compatibility.md)) |
| AppImages in a clean Ubuntu 24.04: start, import, check, play, start again (`packaging/smoke-test.sh`) | PASS, without a graphics card |
| 30 minutes of game time with 180 level starts: memory, files and threads stay level | PASS, before the last corrections |
| All levels played to the end, final scene, credits | UNVERIFIED |
| Sound compared by ear | UNVERIFIED |

The scene check starts each level, walks, turns and shoots, for 94 to 215 pictures. In eight levels (104, 201, 302, 303, 304, 402, 603, 701) the program ended regularly before the script was finished, probably because the hero died; this was not examined. It leaves out the
last row and the rectangles of shadows and added images ([docs/rendering-analysis.md](docs/rendering-analysis.md#check)).

## Hardware

| Test | Result |
|---|---|
| NVIDIA with Vulkan and OpenGL | PASS. The driver reset several times on 2026-12-24 while programs of several projects used the card; the cause is not known |
| OpenGL on Mesa 26.3.3 with its software renderer, after the fix of the upside-down picture (2026-12-26): direction of window and layers, Wayland, X11, scale 1.5 | PASS |
| The other renderer tests there | PASS but for two: an edge differs by 1 of 255 (also before the fix), and with X11 this driver has no vsync |
| OpenGL on NVIDIA after that fix | UNVERIFIED |
| AMD, Intel | BLOCKED |
| Steam Deck | BLOCKED |
| Controllers | BLOCKED; only a virtual one |
| Monitors with 120 Hz and more | UNVERIFIED |
| Suspend and resume | UNVERIFIED |
