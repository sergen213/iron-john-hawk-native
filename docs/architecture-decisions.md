# Architecture decisions

Each entry: what was decided, why, and what was rejected.

## 0. Rewrite the game as native source (2026-12-24, replaces decision 1)

The user wants a true Linux port: the game as our own C++ source, without the original program, a PE loader, a 32-bit code segment or an imitation of
Win32 and DirectX. The program is rewritten one subsystem at a time while the game stays playable, and every function is compared with the original in
the same state before it counts as done ([port-status.md](port-status.md)).

**Reason.** The user does not count a program that runs the original machine code as a native port. **Price.** Much more work than decision 1, and every
function is a chance to change the game; the comparison is there to catch that. *Rejected:* static recompilation and translated decompiler output, which
only hide the original code.

Decision 1 describes what runs until the rewrite is complete. After that it remains as a tool for development.

## 1. Run the original code in a 32-bit code segment (replaced by 0)

The user's own `IJWIN.EXE` is mapped at its address inside our 64-bit process. The processor runs it directly through a 32-bit code segment
(`modify_ldt`), and everything it imports is native C++ (`src/runtime`, `src/win32`).

**Reason.** The behaviour is the original's, with every oddity, and there is nothing to imitate. The program is small and imports only 176
functions from six libraries.

| Rejected | Why |
|---|---|
| Rewrite of the engine | 796 functions to understand and to imitate; every mistake changes the game. Checking it would need the original anyway |
| Translated decompiler output | Derived from the program, so it could not be published |
| Wine or Proton at run time | A project goal excludes it. It would also leave the picture at 640x400 and 14.4 steps a second |
| Emulated processor | Slower and larger, no advantage on x86-64 |

**Price.** x86-64 only. A kernel or sandbox that forbids `modify_ldt` stops the program; `--self-test` checks it.

## 2. Exactly one version of the program

Only the file with the known SHA-256 runs. Hooks and patches compare the code first. **Reason:** addresses are valid for one file. Changed copies
are brought back to the original during the import ([executable-versions.md](executable-versions.md)). *Rejected:* searching for patterns; the disc has
one version, and other copies found are changes of it.

## 3. Capture the drawing list instead of enlarging the finished picture

The enhanced picture is composed from the images that the program draws (`src/scene`, `src/app/scene_view.cpp`).

**Reason.** Only so can figures move between two steps, shadows become soft, lights reach the ground, and each image be enlarged once and kept. The
program still draws its own picture, which gives a check of every pixel ([rendering-analysis.md](rendering-analysis.md#check)).

| Rejected | Why |
|---|---|
| Enlarging the finished picture | Figures and background melt together, everything moves in steps, the work comes again for each picture. Used only for menus and films |
| Drawing straight from the data files | Repeats the engine; order and light would have to be imitated |
| Frame generation with motion vectors | Smears large steps of small figures |

## 4. Interpolation happens in the presentation only

The game keeps its 14.4 steps. The window shows positions between the last two. **Reason:** all rules count steps
([timing-analysis.md](timing-analysis.md)). *Rejected:* running the simulation faster with smaller steps, which would change speeds, collision, chance and all
scripts; guessing ahead, which would have to be taken back at every wall. **Price:** 69 ms delay in Enhanced.

## 5. Widen the table of video modes, keep the game's own camera

The picture is really wider: the program draws more of the map. Scripts and simulation still get the view of 640x400 pixels
([widescreen.md](widescreen.md)). *Rejected:* stretching; cutting off top and bottom; putting pictures of the map beside the view ourselves;
giving scripts the wide view, because aiming, damage and scenes depend on it.

## 6. Classic stays exact

`Preset::Classic` switches everything off that is not needed to run on Linux. Every difference has its own setting. **Reason:** it is the reference for all
other modes and for the comparison with Windows. *Rejected:* "harmless" improvements without a switch.

## 7. No HDR output

**Reason.** The material has 5 or 6 bits per channel and was painted for ordinary monitors. There are no brighter values that an HDR monitor could show;
an HDR signal would be the same picture, brighter. *Rejected:* made-up highlights. Colour can be adjusted
([lighting.md](lighting.md#colour)).

## 8. Enlarge on the processor, in advance or in the background

Results are kept on disk, and the original image is shown until the enlarged one is ready
([enhancement-cache.md](enhancement-cache.md)). **Reason:** better methods than a shader has time for, the same bits on every computer, and nothing to do
again. *Rejected:* neural networks (large models, invented details, different results per device); shipping finished pictures, which would be the
game's art.

## 9. Vulkan and OpenGL behind one small interface

`src/renderer/canvas.h` knows textures, layers and rectangles. **Reason:** 2D needs no more, and OpenGL works where Vulkan does not. *Rejected:* SDL's renderer
(no own shaders for area scaling and light in one pass), a 3D engine.

## 10. Launcher in Qt, game without Qt

The launcher is a separate program. **Reason:** a crash or an update of one does not touch the other, and the game starts quickly. *Rejected:* a launcher drawn by
the game itself; accessibility, file dialogs and translation would have to be written.

## 11. The import copies, and never changes the medium

Game files are copied into the user's data folder, checked with SHA-256 and used read-only. Saved games go to another folder.
**Reason:** a disc can be put away, and repair is possible ([media-import.md](media-import.md)). *Rejected:* playing from the image; running the original setup.

## 12. GPL-3.0

The project is made from sibling projects under GPL-3.0 and takes over xBRZ, which has the same licence. **Rules:** other code needs a compatible licence
and is listed in [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md); code without a licence is not copied; nothing from the game, also nothing derived from it, comes into
the repository or a package. `packaging/check_repository.py` and `packaging/content_gate.py` enforce the last rule.

## 13. FFmpeg for Smacker, small builds in packages

**Reason:** it decodes the films already, under LGPL. Packages contain a build with only the needed decoders ([packaging.md](packaging.md)). *Rejected:* the
original `smackw32.dll` (not ours to give away, and it needs Windows); a decoder of our own.
