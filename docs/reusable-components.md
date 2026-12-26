# Reusable components

Paths are inside the named repository at the named commit. Background: [github-research.md](github-research.md); outside projects:
[external-research.md](external-research.md). State of 2026-12-23.

**Licences.** This project is GPL-3.0. GPL-3.0 code of our own repositories may be copied with its notices. **SA** (all rights reserved)
and **none** (no licence file) may be copied only after the owner agrees to publish the code under GPL-3.0. Ideas are free.

**Suitability**: *seeded* = already in this tree; *take* = fits and may be copied; *idea* = write our own version; *rejected* = looked
suitable and is not.

## Already in this tree

The tree was copied from the local sibling Hooligans (GPL-3.0), which was itself made from pizza2-native `a1599af`.

| Source | Commit | File | Licence | Purpose | Dependencies | Adaptations | Suitability |
|---|---|---|---|---|---|---|---|
| Hooligans, pizza2-native | local, `a1599af` | `src/runtime`; here `src/reference/runtime`, only for `ijh-reference` | GPL-3.0 | Runs 32-bit code inside a 64-bit process | Linux `modify_ldt` | One executable at `0x400000`; memory at `0xB0000` ([external research](external-research.md)) | seeded |
| Hooligans, pizza2-native | local, `a1599af` | its Windows layer; here `src/reference/win32`, only for `ijh-reference` | GPL-3.0 | Windows functions in C++ | SDL3 | COM creation of DirectDraw, DirectInput, Miles and Smacker are new | seeded |
| Hooligans, pizza2-native | local, `a1599af` | `src/renderer` | GPL-3.0 | One canvas on Vulkan or OpenGL, with nearest, area and smooth scaling | SDL3, Vulkan headers, VMA | Optional extra passes for FSR 1 | seeded |
| Hooligans, pizza2-native | local, `a1599af` | `src/app/layout.h` | GPL-3.0 | One mapping for picture, mouse and controller | none | Size of this game's picture | seeded |
| Hooligans, pizza2-native | local, `a1599af` | `src/app/{display,frame_store,script}.*` | GPL-3.0 | Presents the newest picture, scripted tests | SDL3 | Deadlines without drift | seeded |
| Hooligans | local | `src/installer` | GPL-3.0 | Import from disc, image, archive or folder | OpenSSL, libarchive | Files of this game; one BIN with all tracks | seeded |
| Hooligans, pizza2-native | local, `a1599af` | `src/launcher` | GPL-3.0 | Settings, import wizard, diagnostics | Qt 6, SDL3 | Texts and pages | seeded |
| Hooligans, pizza2-native | local, `a1599af` | `packaging` | GPL-3.0 | AppImage in a container, content gate, licence list | podman, docker or bubblewrap | Smacker instead of Indeo in FFmpeg | seeded |

## Picture

| Source | Commit | File | Licence | Purpose | Dependencies | Adaptations | Suitability |
|---|---|---|---|---|---|---|---|
| pizza2-native | `7d431cf2c221` | `src/mirror/{recorder,replay,raster,player,art}.cpp`, `docs/mirror.md` | GPL-3.0 | Redraws each frame at high resolution, checks it against the guest picture and repairs differences | its hooks, renderer, formats | All hooks and blend rules belong to the other game; keep the structure and the check | take the design, later parts of the code |
| pizza2-native | `7d431cf2c221` | `tools/art/pc2art/upscale.py` | GPL-3.0 | 4× upscaling corrected towards the original, with automatic rejection | Python, OpenCV, Real-ESRGAN program | Input from this game's formats | take, for private packs |
| AMD FidelityFX-FSR | `a21ffb8f6c13` | `ffx-fsr/ffx_fsr1.h`, `ffx-fsr/ffx_a.h` | MIT | Edge-aware scaling and sharpening | none | Two passes for both back ends; keep the notice | take, if a comparison favours it |
| xbrzscale | `a2d8dce723e8` | `xbrz/*` | GPL-3.0 | xBRZ on the CPU | none | Work in the background, store the result | take, if wanted for sprites or font |
| kabus22-linux | `2b30b1663913` | `native/texture_pack.cpp:180` `upscale_texture_2x` | SA | 2× without AI; masks stay exact | none for this function | Colour key instead of alpha | idea |
| kabus22-linux | `2b30b1663913` | `native/texture_pack.hpp` | SA | Several packs in order; broken entries are logged once and ignored | FFmpeg for PNG | We have our own PNG code | idea |
| citroen-c4-robot-linux | `c05095e9df44` | `src/game/ui/UiPack.hpp`, `src/core/world_texture_pack.hpp` | SA | Replacement only if the SHA-256 of the original pixels matches; logical size stays | JSON | Key per sprite frame | idea |
| joan-native | `8709901dbf12` | `src/engine/hd_pack.hpp` | SA | Packs that mirror original paths | none | Names instead of hashes: several versions of a file cannot be told apart | rejected in favour of hashes |
| hotrod-native | `1900dc56a494` | `src/render/renderer.h` | GPL-3.0 | 3D renderer | glm, volk | – | rejected: far too large for 2D |

## Timing

| Source | Commit | File | Licence | Purpose | Dependencies | Adaptations | Suitability |
|---|---|---|---|---|---|---|---|
| golazo99 | `78052d0f6051` | `renderer/include/f99/renderer/frame_pacer.hpp` | GPL-3.0 | Even deadlines, no burst after a stall | none | Final spin costs CPU time; shorten it for the Steam Deck | take |
| bugs-bunny-time-linux | `41f234893347` | `apps/bbtime/fixed_step.h` | SA | Fixed simulation step with interpolation | none | The original program owns the simulation | rejected |
| sotr-native | `5126bf18669f` | `cadence.hpp` | none | Pacing of generated frames | Vulkan | – | rejected |

## Sound and disc

| Source | Commit | File | Licence | Purpose | Dependencies | Adaptations | Suitability |
|---|---|---|---|---|---|---|---|
| pusu-uyanis-linux | `990d65c3597e` | `src/importer.cpp` | SA | Checks error codes of raw sectors | libarchive | Stop at the pregap, not at track 2 | idea |

## Input

| Source | Commit | File | Licence | Purpose | Dependencies | Adaptations | Suitability |
|---|---|---|---|---|---|---|---|
| hotrod-native | `1900dc56a494` | `src/input/actions.{h,cpp}` | GPL-3.0 | Bindings as text and JSON, conflicts, calibration, dead zone | SDL3, JSON, its settings | Replace the action list; output is a DirectInput key or joystick value | take |
| hotrod-native | `1900dc56a494` | `src/input/input_system.{h,cpp}` | GPL-3.0 | Devices and capture of a new binding | SDL3 | Drop wheel and pedals | take in parts |
| hotrod-native | `1900dc56a494` | `tests/unit/input_bindings.cpp`, `tests/unit/input_system.cpp` | GPL-3.0 | Tests for the above | its test framework | Fit to GoogleTest if needed | take with the code |
| joan-native | `8709901dbf12` | `src/engine/game_input_pad.cpp` | SA | Menu repeat, stick as pointer, rumble | SDL3, glm | Feeds the guest's mouse and keys | idea |
| citroen-c4-robot-linux | `c05095e9df44` | `src/platform/runtime.cpp:179-225` | SA | Short key presses survive until the next tick | SDL3 | Matters where the guest polls the state instead of reading buffered events | idea |
| toyota-trafik-oyunu | `52d514669d5c` | `src/app/diagnostics.cpp` | SA | Input as text for replays | none | The game has its own recording; try that first | idea |

## Inspector

| Source | Commit | File | Licence | Purpose | Dependencies | Adaptations | Suitability |
|---|---|---|---|---|---|---|---|
| openunderworld-editor | `1110751ddcda` | `src/edit/AssetCatalog.hpp` | SA | Catalogue on a worker thread, `poll()` on the main thread | its readers | GOB archives | idea |
| openunderworld-editor | `1110751ddcda` | `src/editor/Panel.hpp` | SA | A panel registers itself | Dear ImGui | A few pages do not need it | idea |
| openunderworld-editor | `1110751ddcda` | `src/edit/History.hpp` | SA | Undo and redo | JSON | – | rejected: an inspector changes nothing |

## Packaging and updates

| Source | Commit | File | Licence | Purpose | Dependencies | Adaptations | Suitability |
|---|---|---|---|---|---|---|---|
| pizza2-native | `7d431cf2c221` | `.github/workflows/{ci,appimage,release}.yml` | GPL-3.0 | Checks, AppImage and draft release | GitHub Actions | Names | take |
| golazo99 | `78052d0f6051` | `launcher/src/updates.cpp` | GPL-3.0 | Replaces the AppImage after a SHA-256 check | Qt Network (not linked now) | Names of files and repository | take, if automatic updates are wanted |
| openunderworld | `e21296b57cbc` | `src/update/Update.hpp` | SA | Signed update with journal and rollback | libsodium | – | rejected: too large for one file |
| joan-native | `8709901dbf12` | `packaging/release/build_release.py` | SA | Reproducible release with source archive | Python, Arch Linux | – | rejected: our packaging covers it |
| etiyami | `3234fd6595af` | `native/install_ownership.hpp` | SA | Uninstall removes only installed files | none | Import manifest | idea |
