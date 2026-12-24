# Test results

**Draft.** State of 2026-12-23, on CachyOS, Ryzen 7 5700X3D, GTX 1080 Ti. The source was commit `a74fc6d` with changes that were not committed yet, so everything has to be run again for a release.
PASS, FAIL, SKIPPED, BLOCKED (cannot be run here), UNVERIFIED (not run). How to run the tests: [docs/testing.md](docs/testing.md).

## Without the game

| Test | Result |
|---|---|
| Importer, 48 tests, GCC and Clang, also with address and undefined-behaviour sanitizers | PASS |
| File formats, 34 tests, GCC, and Clang with sanitizers | PASS |
| 780,000 damaged files given to the format readers, with sanitizers | PASS |
| Input, 23 tests, GCC, and Clang with sanitizers | PASS |
| All tests together in one build | UNVERIFIED |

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
| Comparison with the original under Wine 11.23, 28 level scenarios, menu, credits, film, saving: 191 comparisons of pictures, game state and saved games | PASS, 191 of 191 ([docs/reference-baseline.md](docs/reference-baseline.md)) |
| Saved games: 28 tests with the real menus, automatic saves, killed process, full disk, damaged slots | PASS ([docs/save-compatibility.md](docs/save-compatibility.md)) |
| AppImage in a clean Ubuntu 24.04 | UNVERIFIED for the present state |
| All levels played to the end, final scene, credits | UNVERIFIED |
| Sound compared by ear | UNVERIFIED |

The scene check starts each level, walks, turns and shoots, for 94 to 215 pictures. In eight levels (104, 201, 302, 303, 304, 402, 603, 701) the program ended regularly before the script was finished, probably because the hero died; this was not examined. It leaves out the
last row and the rectangles of shadows and added images ([docs/rendering-analysis.md](docs/rendering-analysis.md#check)).

## Hardware

| Test | Result |
|---|---|
| NVIDIA with Vulkan and OpenGL | PASS |
| AMD, Intel | BLOCKED |
| Steam Deck | BLOCKED |
| Controllers | BLOCKED; only a virtual one |
| Monitors with 120 Hz and more | UNVERIFIED |
| Suspend and resume | UNVERIFIED |
