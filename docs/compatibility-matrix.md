# Compatibility and enhancement matrix

**Built**: exists. **Verified**: PASS, FAIL, SKIPPED, BLOCKED or UNVERIFIED, with the method. "Last verified" is the commit; `a74fc6d+` means changes on top of it that were not committed on
2026-12-23, when the original program still ran inside of ours. `port` is the native port of 2026-12-26, also not committed. Rows without `port` have not been
checked again since the rewrite. Cost is that of the feature while playing; "none" means nothing that could be noticed, not a measurement, unless a number is given.

## Compatibility

| Feature | Original | Built | Verified by | State | Known differences | Cost | Open | Source | Last verified |
|---|---|---|---|---|---|---|---|---|---|
| Import | setup copies files | yes | five real media, 48 tests | PASS | no original setup is run | - | CD drive | `src/installer` | `a74fc6d+` |
| Start of the program | Windows 95/98 | yes | runs of all levels without `IJWIN.EXE` | PASS | - | - | other kernels | `src/app/program_own.cpp`, `src/runtime` | `port` |
| Picture of levels | 640x400, RGB565 | yes | compared with the original in the same process | PASS | - | none | - | `src/port/drawing.cpp`, `src/host/picture.cpp` | `port` |
| Menus, dialogs, credits | up to 70 pictures a second | yes | run with a virtual gamepad; [baseline](reference-baseline.md) | PASS for the menus | - | none | credits to the end | `src/port/screens.cpp`, `src/host/picture.cpp` | `a74fc6d+` |
| Speed of the game | 14.4 steps a second | yes | counted in the benchmark | PASS | - | none | comparison: [baseline](reference-baseline.md) | `src/host/clock.cpp`, `src/game/timing.cpp` | `a74fc6d+` |
| Movement, collision | [analysis](collision-analysis.md) | yes | state after every step equal to the original, recorded input in 22 levels; [how](testing.md#comparison-with-the-original) | PASS for that | - | none | whole campaign | `src/port/collision.cpp`, `src/port/physics.cpp` | `port` |
| Weapons, enemies | [analysis](gameplay-analysis.md) | the scripts of the game data, run by our code | the same runs | PASS for that | - | none | play | `src/port/script.cpp` | `port` |
| Keyboard, mouse | DirectInput | yes | 23 tests, runs | PASS | short presses are not lost | none | - | `src/input`, `src/host/input.cpp` | `a74fc6d+` |
| Sounds | Miles, 16 at once | yes | runs without a device | UNVERIFIED by ear | smoother resampling | none | listen | `src/host/sound.cpp`, `src/host/music.cpp`, `src/audio` | - |
| Music | CD tracks 2 to 10 | yes | 9 tracks found | UNVERIFIED by ear | no waiting for the drive | none | listen | the same | - |
| Films | Smacker | yes | intro shown and skipped | PASS for that | - | none | all 39 | `src/video`, `src/host/film.cpp` | `a74fc6d+` |
| Saved games | six slots | yes | [save-compatibility.md](save-compatibility.md) | see there | safe writing, backups | none | see there | `src/game/saves.cpp` | see there |
| Levels | 22 | yes | each one started and walked in | PASS for the start | - | - | campaign: [table](level-compatibility.md) | - | `a74fc6d+` |

## Enhancements

All of them are off in Classic.

| Feature | Original | Built | Verified by | State | Known differences | Cost | Open | Source | Last verified |
|---|---|---|---|---|---|---|---|---|---|
| Composed picture | drawn in software | yes | `--check-scene`, 22 levels, 3653 pictures | PASS | 69 ms later; two oddities of blending are not repeated | 0.39 ms per picture (median, 1920x1080, Ultra) | - | `src/scene`, `src/app/scene_view.cpp` | `a74fc6d+` |
| Enlarged pictures | none | yes | tests, comparison by eye | PASS | - | processor time once, up to 4 GB on disk | - | `src/enhance` | `a74fc6d+` |
| Soft contours | hard | yes | measured areas, tests | PASS | small sparks lose up to 13 % of their area | with the above | slanted seams of masks | `src/enhance` | `a74fc6d+` |
| Smooth movement | steps | yes | by eye | UNVERIFIED on fast monitors | animation stays at 14.4 | a new picture for each refresh | monitors | `src/app/scene_view.cpp` | - |
| Smooth camera | steps | yes | read | UNVERIFIED | - | the same | monitors | the same | - |
| Wide picture | 16:10 | yes | 22 levels seen in 16:9; `--check-scene` in five levels | PASS before the last change | [two cameras](widescreen.md#two-cameras) | none | play scenes | `src/game/view.cpp` | `a74fc6d+` |
| Light on the ground | none | yes | by eye | UNVERIFIED | passes through walls | none | - | `src/app/scene_view.cpp` | - |
| Soft and contact shadows | hard | yes | by eye | UNVERIFIED | - | none | - | the same | - |
| Colour settings | none | yes | `tests/renderer` | see [TEST_RESULTS.md](../TEST_RESULTS.md) | - | none | - | `src/renderer/shaders` | - |
| Controllers | joystick with two buttons | yes | whole run with a virtual one | PASS | - | none | real devices | `src/input` | `a74fc6d+` |
| Own keys | none | yes | tests, runs | PASS | - | none | - | `src/input` | `a74fc6d+` |
| Automatic saves | none | yes | [checkpoint-system.md](checkpoint-system.md) | see there | - | none | see there | `src/game/saves.cpp` | see there |
| Launcher | none | yes | `tests/launcher` | see [TEST_RESULTS.md](../TEST_RESULTS.md) | - | separate program | - | `src/launcher` | - |
| Inspector | none | yes | [resource-inspector.md](resource-inspector.md) | see there | - | separate program | see there | `src/inspector` | see there |
| HDR | none | no | - | - | [decision](architecture-decisions.md#7-no-hdr-output) | - | not planned | - | - |
