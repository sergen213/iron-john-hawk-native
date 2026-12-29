# Compatibility

States: **PASS** tried and good, **FAIL** tried and bad, **BLOCKED** cannot be tried now, **UNVERIFIED** not tried. State of 2026-12-23.

## Copies of the game

| Copy | State |
|---|---|
| CD image of `IJ980826` with CUE | PASS, complete |
| The same as an ISO or as a folder | PASS, without music |
| RAR archive with the image | PASS, complete |
| Reduced copy ("rip") of 2005 | PASS, incomplete: no music, films shortened |
| CD in a drive | UNVERIFIED |
| Other editions or languages | none known; other programs are refused ([details](docs/executable-versions.md)) |

## Levels

The table with one line per level is in [docs/level-compatibility.md](docs/level-compatibility.md).

| Check | State |
|---|---|
| All 22 levels start, and the hero can walk, turn and shoot in them | PASS (scripted runs of 13 to 20 seconds) |
| Played from beginning to end | UNVERIFIED |

## Systems

| System | State |
|---|---|
| CachyOS, NVIDIA GTX 1080 Ti (driver 580), Vulkan and OpenGL | PASS |
| AMD graphics | UNVERIFIED |
| Intel graphics | UNVERIFIED |
| Steam Deck | UNVERIFIED, see [docs/steam-deck.md](docs/steam-deck.md) |
| Ubuntu 24.04, AppImage in a container without a display | see [TEST_RESULTS.md](TEST_RESULTS.md) |
| Other processors than x86-64 | does not work |
| Kernels or sandboxes that forbid `modify_ldt` | not needed since 0.2.0; version 0.1.2 and older do not work there |

## Saved games

| | |
|---|---|
| The six games on the disc, games of an installed copy | see [docs/save-compatibility.md](docs/save-compatibility.md) |
| Presets and picture settings | do not touch saved games |

A table with every feature is in [docs/compatibility-matrix.md](docs/compatibility-matrix.md).
