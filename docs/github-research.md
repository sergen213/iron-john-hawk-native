# Research in our own repositories

State of 2026-12-23. What we take from each component: [reusable-components.md](reusable-components.md). Other people's projects:
[external-research.md](external-research.md).

Shallow clones lie in `.references/` (ignored by Git) and were only read. The siblings Hooligans, PizzaConnection2 and CM4 were read
in place.

**Licence**, read in each clone: **GPL** = GPL-3.0. **SA** = "source-available", all rights reserved by sergen213. **none** = no licence
file. The owner is the same as here, but code under SA or none may enter this GPL-3.0 repository only after he agrees.

**Depth**: *source* = the named files were opened for this project. *start of file* = only the first lines of the named file were read. *sibling* = the
remark comes from the research documents of Hooligans, PizzaConnection2 or CM4 and was not repeated. Nothing was built or run.

## Most useful

| Repository | Commit | Licence | Depth | What was found |
|---|---|---|---|---|
| Hooligans (local, not published) | read while at `639cd7e` | GPL | build files, documents | This tree was copied from it |
| [pizza2-native](https://github.com/sergen213/pizza2-native) | `7d431cf2c221` | GPL | source | The base of Hooligans. Has the "mirror" that Hooligans removed: high-resolution redraw beside the running original |
| [hotrod-native](https://github.com/sergen213/hotrod-native) | `1900dc56a494` | GPL | source | The only complete remapping under GPL: `src/input/actions.h` |
| [golazo99](https://github.com/sergen213/golazo99) | `78052d0f6051` | GPL | source | Frame limiter; AppImage update with checksum |
| [citroen-c4-robot-linux](https://github.com/sergen213/citroen-c4-robot-linux) | `c05095e9df44` | SA | source | Art packs bound to the hash of the original pixels; gamepad and rumble |
| [kabus22-linux](https://github.com/sergen213/kabus22-linux) | `2b30b1663913` | SA | source | Upscaling on the user's machine; several packs with priority |
| [joan-native](https://github.com/sergen213/joan-native) | `8709901dbf12` | SA | source | Gamepad in menus, stick as pointer, remapping page; HD packs |
| [openunderworld-editor](https://github.com/sergen213/openunderworld-editor) | `1110751ddcda` | SA | source | Editor with registered panels, catalogue on its own thread, undo |

## The others

| Repository | Commit | Licence | Depth | Remark |
|---|---|---|---|---|
| CM4 (local, no commit yet) | – | GPL | documents | Same base as Hooligans, for a GDI game without DirectDraw |
| [worldcup98-native](https://github.com/sergen213/worldcup98-native) | `568a634e1787` | SA | start of `fe_screen.hpp`; sibling | Menus composed from separate pictures. Recorded bug: pointer scaled over the whole window, not over the picture |
| [bugs-bunny-time-linux](https://github.com/sergen213/bugs-bunny-time-linux) | `41f234893347` | SA | source of `fixed_step.h`; sibling | Fixed 30 Hz step with interpolation; compared with the original tick by tick |
| [pusu-uyanis-linux](https://github.com/sergen213/pusu-uyanis-linux) | `990d65c3597e` | SA | start of `gamepad.hpp`; sibling | First controller keeps the input until it is unplugged; checks raw CD sectors |
| [openunderworld](https://github.com/sergen213/openunderworld) | `e21296b57cbc` | SA | start of `Update.hpp`; sibling | Signed updater with journal; container recipe behind our packaging |
| [toyota-trafik-oyunu](https://github.com/sergen213/toyota-trafik-oyunu) | `52d514669d5c` | SA | start of `diagnostics.cpp` | Input recording as text |
| [etiyami](https://github.com/sergen213/etiyami) | `3234fd6595af` | SA | start of `install_ownership.hpp` | Removes only files it installed |
| [ikv-linux](https://github.com/sergen213/ikv-linux) | `047bd84bd905` | SA | start of `updates.hpp`; sibling | Signed update packages, limits on extraction |
| [supercan-linux](https://github.com/sergen213/supercan-linux) | `65a5c4acb00a` | SA | start of `timing.cpp` | Exact x87 results; not needed at that time, because the original code ran on the CPU |
| [openanniversary](https://github.com/sergen213/openanniversary) | `441eda154b94` | SA | start of `Window.cpp`; sibling | 3D engine, nothing beyond hotrod-native |
| [sotr-native](https://github.com/sergen213/sotr-native) | `5126bf18669f` | none | start of `cadence.hpp` | Vulkan layer that paces another game; not applicable |

`gh repo list sergen213` shows no further port of an old Windows game. Only pizza2-native has an `AGENTS.md`.

## Findings by subject

**Executing the original.** Only pizza2-native and the projects made from it do this.

**Upscaling.** Two very different ways exist.

1. *Scale the finished picture.* `src/renderer/shaders/sprite.frag` (same file in pizza2-native) already scales the guest's 16-bit or
   32-bit picture with nearest, exact area (sharp bilinear when enlarging) or a Catmull-Rom filter that cannot ring. No repository has
   xBRZ or HQx. FSR 1 passes exist in bugs-bunny-time-linux (`engine/render_vk/src/fsr.cpp`), without a free licence; AMD's MIT original is the better start.
2. *Redraw the frame.* The mirror of pizza2-native (`docs/mirror.md`, `src/mirror`) hooks 29 drawing functions and notes what each
   draws. A second thread repeats the frame in software at the original size and as GPU work at N times the size with better art. It
   then **compares the software result with the guest picture in every frame** and takes differing rectangles from the guest.
   An unknown or wrong draw therefore costs sharpness, never correctness. For a game with separate tiles and sprites this is the
   strongest idea found. It needs the addresses of this game's drawing functions first.

**Art packs and cache.**

- Key: hash of the *decoded* original pixels, not the file name. citroen (`src/game/ui/UiPack.hpp`) uses SHA-256 and keeps the original
  logical size, so layout and hit boxes cannot move. kabus22 (`native/texture_pack.hpp`) includes width and height in a 64-bit hash.
- Upscaling without AI: kabus22 `upscale_texture_2x` spreads visible colour into transparent pixels first (no key-colour fringes), then uses
  Scale2x for up to 16 colours and Lanczos with mild sharpening for others. Alpha is only enlarged by nearest pixel, so masks stay exact.
- Upscaling with AI: pizza2-native `tools/art/pc2art/upscale.py` corrects the result until its average equals the original, limits colours to
  the neighbourhood and falls back to Lanczos when a check fails. Its comment records that the sharper Real-ESRGAN model draws scratches and
  letter-like marks into floors and walls. The outline always comes from the original mask.
- Packs made from the game's art stay on the user's machine; all of these projects say so.

**Frame pacing.** golazo99 `renderer/include/f99/renderer/frame_pacer.hpp` keeps even deadlines and does not catch up after a stall, but spins
for the last 1.5 ms. pizza2-native `src/app/display.cpp` (`Display::run`) sleeps on events and draws only when the guest has a new picture. The start
of the next slot counts from the end of the last draw, so its limiter drifts below the requested rate; golazo99's deadlines
do not. Both limit only what is shown. The game's own speed must be controlled where the guest waits or flips.

**CD audio.** No repository replaces Miles' `AIL_redbook_*`. Hooligans has MCI in its `winmm.cpp`; this game does not import winmm.

**Controllers.**

- hotrod-native (`src/input/actions.h`, `input_system.h`) has everything: keys, mouse, pad and joystick in one text form, calibration, dead zone
  that still reaches full range, search for conflicts, and three rules for a conflict (swap, replace, allow). Tests exist
  (`tests/unit/input_bindings.cpp`, `input_system.cpp`).
- joan-native (`src/engine/game_input_pad.cpp`) has menu repeat (0.4 s, then 0.1 s), pointer movement by stick with a squared curve, and
  gives control back as soon as the mouse moves. Rebinding page: `src/engine/menu_options.cpp:346`.
- citroen (`src/platform/runtime.cpp:179`) keeps a key press until the next game tick reads it, so a short press between two ticks is
  not lost. Its pad layout is fixed; only keys can be changed.
- Here the game reads the key codes of the original, so an action must become a key code or a joystick state, not a new game action.

**Inspector and editor.** Both editors separate a data model without interface (`src/edit`) from the application and test it alone. Both register
panels from their own file (`src/editor/Panel.hpp`). Both draw with Dear ImGui inside the game's process; our seeded launcher uses Qt.

- openunderworld-editor `src/edit/AssetCatalog.hpp`: a catalogue that a worker thread fills, read with `poll()`.
- Original data is never changed; edits are separate project files.

An inspector needs the catalogue, the preview and the export. Undo, gizmos, scripting graphs and play sessions belong to 3D level editors and are not
needed for a viewer.

**AppImage and updates.** The packaging of pizza2-native builds in an Ubuntu 24.04 container, tests the image and refuses files nobody
reviewed (`packaging/`, `.github/workflows/appimage.yml`). For updates,
golazo99 `launcher/src/updates.cpp` replaces the running AppImage after a SHA-256 check and avoids GitHub's limit of 60 API calls per hour by
reading where `releases/latest` redirects. openunderworld, joan-native and citroen sign their updates (Ed25519); that is more than one AppImage needs.

## Lessons that apply here

- Images built on Arch need the newest glibc; release images come from the container.
- An AppImage that relied on Ubuntu's libraries failed on CachyOS: bundle everything except drivers.
- Send digits to test scripts as text, not as keys; `shot` saves the guest picture, `window` the real output (pizza2-native).
- Never rebuild an art pack while a test runs.
- Keep "tested" and "equal to the original" apart in every status table (bugs-bunny-time-linux).
