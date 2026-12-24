# External research

State of 2026-12-23. How sure each statement is:

- **Confirmed**: read in the supplied files, or measured on them. Addresses belong to the executable of the original disc
  (sha256 `6dd5cd80…506f`). They were read in the disassembly; nothing was run.
- **Report**: somebody published it; not checked here.
- **Hypothesis**: our explanation; needs a test.

Our own repositories are in [github-research.md](github-research.md).

## The game

| Topic | Finding | Source | Status |
|---|---|---|---|
| Release | 1998, Windows, United States and Canada | [MobyGames releases, archived][mobyrel] | Report |
| Disc date | Volume `IJ980826`, created 1998-08-26 | ISO 9660 header of the supplied image | Confirmed |
| Developer, publisher | JVC Digital Arts Studio, Inc. for both; distributed by Capcom U.S.A. | [MobyGames releases, archived][mobyrel]; the box names both companies ([front][box1], [back][box2]) | Report |
| Rating | ESRB Teen: Animated Blood and Gore, Mild Language | [ESRB][esrb] | Report |
| Codes | ISBN 0-9666467-0-3, barcode 0 09119 98401 0 | [Redump 125677][redump] | Report |
| Other regions, translations | None found. Redump, MobyGames and old-games.ru list one English edition | the pages above, [old-games.ru][og] | Unknown whether more exist |
| Official patch | None found | searches below | Unknown |
| Critics | One rating, 20 % | [MobyGames, archived][moby] | Report |
| Setting | 1944. John Hawk looks for his father and the Lemurian Shards of Power on a Pacific island | [box back][box2] | Report |
| Advertised features | "22 beautifully hand rendered, action-packed levels", "Vibrant 32-bit graphics" | [box back][box2] | Report, publisher's text |

old-games.ru gives Japan as the country of origin and Capcom as publisher. The other sources contradict both: the studio had a
Los Angeles address ([business register][la]) and the box says "distributed by Capcom".

**Credits** (48 people, [MobyGames, archived][moby]). Lead programmer Wade Brainerd; programmers Evan Olson, David Richey, Seong Lee
and George Kenney; assistant programmers Jack Russell (lead), Akihiro Akaike and David Chung; art director Glenn Price; lead
artists Kouros Moghaddam and Dana Williams. The page with all names is not in the web archive.

**System requirements.** No original source was found; the available box scans do not show them. The text file of a 1998 pirate
release (`CLASS.NFO` in the supplied rip) says Pentium 166, 32 MB memory, 400 MB disk, DirectX 6, Windows 95 or 98. Weak evidence.
Confirmed: the program refuses processors that are not Pentium compatible, and UMC processors (messages at `0x4496ac` and beside it).

**Levels.** Confirmed: `levels/` holds 22 archives, which equals the number on the box. Whether each one is a playable level is
unknown; `SCRPTMPL.GOB` sounds like a script template (hypothesis).

| Folder | Archives |
|---|---|
| `1Beach` | `BEACH`, `BKBEACH`, `CAVEPOS`, `Ship` |
| `2Cliff` | `CLIFF` |
| `3Desert` | `DESERT`, `SCRPTMPL`, `SUBWORLD`, `WRATHPK` |
| `4jungle` | `Burial`, `JUNGLE`, `SWAMP` |
| `5temple` | `Ltemple`, `TRAP` |
| `6Nazi` | `ARCHIVE`, `BRIDGE`, `FACTORY`, `LAB` |
| `7Diablo` | `MTDIABLO` |
| `8Keep` | `EBEACH`, `KEEP1`, `KEEP2` |

**Play.** Isometric view, platform jumping, traps, simple object puzzles, an inventory with limited places, limited ammunition,
revolver, shotgun and a kind of rocket launcher ([old-games.ru][og]). Hidden exploding barrels ([TV Tropes][tvt]).

**Controls: unknown.** No manual, key list or guide was found. The old-games.ru review says only that jumping and fighting need practice and
that the one complete review it found complained about the controls. Read the keys from the program or the game's own menu.

## Technology

| Topic | Finding | Status |
|---|---|---|
| Compiler | Watcom C/C++32 run time, linker version 2.18, link date 1998-08-06 | Confirmed: string and PE header |
| Picture | DirectDraw through COM: the file holds the ids of `DirectDraw`, `IDirectDraw2` and surface versions 2 and 3, and has no import of `ddraw.dll` | Confirmed: file offsets `0x2c430` to `0x2c490` |
| Input | DirectInput keyboard, mouse and joystick (`KEY:`, `MOUSE:` and `JOY:` messages; id of `IDirectInputDevice2`) | Confirmed |
| Sound | Miles Sound System (`mss32.dll`), 41 functions | Confirmed: import table |
| Music | CD audio through Miles (`AIL_redbook_open`, `_play`, `_status`, `_tracks`, …), not through MCI | Confirmed: import table |
| Films | Smacker (`smackw32.dll`), 9 functions, sound through Miles | Confirmed: import table |
| Archives | `.GOB`; no public description or extraction tool found for this game | Searched, see below |
| Engine | No sign of a licensed engine was found | Hypothesis: own engine |

The name GOB is also used by other games. Nothing here shows that the formats are related.

### Findings in the executable that change our work

1. **Writes to `0xB0000`.** At start (`0x4032a4` → `0x4068f4` → `0x402b80`) the program clears 4,000 bytes at `0xB0000`, the text memory
   of a monochrome second monitor. This happens always, whatever the settings are. With `[Debug] Messages=1` every message is
   also written there as 80×25 text (`0x402bc3`). `src/runtime/memory.cpp`
   maps memory there for this reason (`vm.mmap_min_addr` is 65536, so Linux allows it). Tests can read the game's own messages from it.
2. **What the "fix" does.** The six bytes that differ in the supplied `fix/ijwin.exe` are the disc check (`0x41803e`, `0x4181f0`) and a
   `ret` at the start of exactly these two functions. old-games.ru describes the archive as a patch against "the problem with saves, and
   crashes and hangs" ([files page][ogf]). *Hypothesis:* on Windows NT and later `0xB0000` belongs to the program's own memory, so
   the writes destroy its data. If so, our host has neither the bug nor a need for the patch, because of point 1.
3. **Built-in recording and replay.** The parser at `0x403ae8` accepts `-W <file>` (record), `-R <file>` (replay), `-X` (meaning
   unknown) and a bare name. The bare name is stored in a recording and used as the level to start. The input modules save and read
   their state for it. This could give repeatable tests and a direct start of a level. **UNVERIFIED**: not run yet.
4. **Settings** in `IronJohn.INI`, names from the string table: `[Debug]` `Messages`, `LogWarnings` (writes `ERROR.LOG`); `[Paths]`,
   `[Build]` and `[Options]` with `WRKPath`, `TMPPath`, `SAVPath`, `CDDPath`, `LCDPath`, `LHDPath`, `SMKPath`, `VBEPath`, `ReadXFiles`,
   `WriteXFiles`, `ReadBinaryText`, `WriteBinaryText`, `Violence`, `NoCDAudio`, `NoJoystick`, `MouseSensitivity`, `SoundVolume`, `MusicVolume`,
   `MinDiskFree`, `MaxDiskUsed`. The supplied rip sets only `[Paths] CDDPath=.\`.
5. **Disc check.** The program looks for `IRONJOHN.ICO` below the disc path (`0x4181b0`). If it is missing the user sees "The game CD
   is required to continue". An unmodified executable therefore needs a disc view with that file.

## The supplied disc image

Compared with the hashes of [Redump 125677][redump], copied at the [Internet Archive][iausa].

| Part | Result | Status |
|---|---|---|
| Data track | First 268,378 sectors have the Redump MD5 `f4e5ba42…ec31d` | PASS |
| Tracks 2 to 9 | Same MD5 after a shift of 667 samples (2,668 bytes): the drive's read offset was not corrected | PASS |
| Track 10 | The shift would need 2,668 bytes behind the end of the image | UNVERIFIED |

**Trap for the importer.** `IJ980826.cue` has no pregap entry, so track 1 seems to be 268,528 sectors long. The last 150 of them
(268,378 to 268,527) are the pregap of track 2 and have no data sector header. A check of every "data" sector up to the start of track 2
fails on a perfect image.

Track lengths by Redump: 02 2:27, 03 1:46, 04 1:06, 05 1:21, 06 1:51, 07 1:03, 08 1:06, 09 1:53, 10 1:35. Which track belongs to which
level is unknown. The three archives in the repository root have the same sizes as the three downloads at [old-games.ru][ogf]: rip,
fix (both 2011) and disc image (2013).

## Problems on current Windows

Only one public statement about faults was found: the patch description above. The fix archive also carries DxWnd with these
settings: region 0 to 639 by 0 to 439, `FPSLimit0=60`.

- *Hypothesis:* the visible picture is 640×440. Check it against the size that the game requests.
- *Hypothesis:* the game runs too fast without a limit, because its speed depends on the picture rate. The limit of 60 is a choice of
  the person who made the archive, not proof of the original rate. Measure it before the timing is decided.

| Looked for | Result |
|---|---|
| PCGamingWiki | No page (404 for the title, no title starting with "Iron John") |
| GitHub, GitLab | No repository, no code and no issue with the title |
| Lutris | [An empty entry][lutris] without install script |
| Steam, GOG | Not sold, so ProtonDB can have no entry for a Steam version |
| My Abandonware | No entry found |
| cnc-ddraw source | No mention of the title or of `ijwin` |
| Native port, remake, extraction tool | **None found** |

Not readable: Wine AppDB (browser check), GameSpot, GameFAQs and today's MobyGames (HTTP 403; archived copies were used), DxWnd's list of
profiles. No statement about their content.

For comparison: [recording, part 1][yt] (found, not watched), [soundtrack page][kh] (unlicensed copies; use only the user's disc).

## DirectDraw wrappers

| Project | Checked | Licence, read in its file | Use here |
|---|---|---|---|
| [cnc-ddraw](https://github.com/FunkyFr3sh/cnc-ddraw) | `279a057ee7e1`, 2026-08-30 | MIT | None: a Windows DLL |
| [DDrawCompat](https://github.com/narzoul/DDrawCompat) | `41439665b9b2`, 2026-10-13 | 0BSD | None: needs Windows' own DirectDraw, its README excludes Wine |
| [dxwrapper](https://github.com/elishacloud/dxwrapper) | `4be432bb281e`, 2026-12-21 | zlib style, parts under other licences | None: a Windows DLL |
| [DxWnd](https://sourceforge.net/projects/dxwnd/) | description only | Not stated in the [project data](https://sourceforge.net/rest/p/dxwnd) | None: Windows program |

A host that implements the few interfaces the game uses is smaller than a port of any of them.

## Picture scaling

"May enter" means: may be combined with a GPL-3.0 program if its notices are kept. This is our reading of the licences, not legal
advice.

| Technique | Source and commit | Licence | May enter | Suitability for this game |
|---|---|---|---|---|
| Sharp bilinear, area, limited Catmull-Rom | our `src/renderer/shaders/sprite.frag` | GPL-3.0 | already here | Good default: true to the original, cheap, works at any size |
| `SDL_SCALEMODE_PIXELART` | [SDL](https://github.com/libsdl-org/SDL) `1c9049e0e89b` `include/SDL3/SDL_surface.h` | Zlib | yes | Only for SDL's own renderer, since SDL 3.4.0. We need 3.2.0 and have the same effect in our shader |
| FSR 1 (EASU, RCAS) | [FidelityFX-FSR](https://github.com/GPUOpen-Effects/FidelityFX-FSR) `a21ffb8f6c13` `ffx-fsr/ffx_fsr1.h` | MIT | yes | Best candidate for pre-rendered backgrounds; two passes. Made for anti-aliased pictures, so dithering and hard sprite edges need a look |
| ScaleFX | [slang-shaders](https://github.com/libretro/slang-shaders) `3f4b8a3570d7` `edge-smoothing/scalefx` | MIT | yes | For hand-drawn pixels: text, interface. Five passes |
| xBR | same, `edge-smoothing/xbr` | mostly MIT, some files GPL: check each | yes | As ScaleFX; can make painted surfaces look like plastic |
| xBRZ | [xbrzscale](https://github.com/atheros/xbrzscale) `a2d8dce723e8` `xbrz/xbrz.cpp`; also `edge-smoothing/xbrz` | GPL-3.0 with a linking exception that we do not need | yes | On the CPU for single sprites, in the background, with a cache |
| Scale2x, EPX | `edge-smoothing/scalenx` | GPL, one file "license GPL, I think" | yes; not that file | The rule is ten lines; writing it is simpler |
| MMPX | `edge-smoothing/scalenx/shaders/mmpx.slang` | MIT | yes | Interface and font at exactly 2× |
| HQ2x to HQ4x | `edge-smoothing/hqx` | LGPL-2.1-or-later | yes | Needs lookup pictures; older look |
| NNEDI3 | `edge-smoothing/nnedi3` | LGPL-3.0; the four files by Hyllian GPL | yes | Good on rendered pictures, exactly 2×, expensive |
| ArtCNN | `edge-smoothing/artcnn` | MIT, some files LGPL-3.0 | yes | Small neural net for drawings; try on backgrounds offline |
| CuNNy | `edge-smoothing/cunny` | GPL-3.0 | yes | As ArtCNN |
| NVIDIA Image Scaling | `edge-smoothing/nis` | MIT | yes | Alternative to FSR 1 |

Two warnings about slang-shaders. The collection has no common licence; each file counts, and some (for example
`pixel-art-scaling/shaders/smootheststep.slang`) name none and may not be used. Its FSR files are marked "Unlicense" although the
algorithm comes from AMD's MIT code: take AMD's header and keep AMD's notice.

A scaler for the whole picture treats background, sprites, text and light in the same way. Better results need the separate draws of the
game; see "mirror" in [github-research.md](github-research.md).

[moby]: https://web.archive.org/web/20250303205517/https://www.mobygames.com/game/223533/iron-john-hawk-the-shards-of-power/
[mobyrel]: https://web.archive.org/web/20240727174250/https://www.mobygames.com/game/223533/iron-john-hawk-the-shards-of-power/releases/windows/
[og]: https://www.old-games.ru/game/3200.html
[ogf]: https://www.old-games.ru/game/download/3200.html
[esrb]: https://www.esrb.org/ratings/3154/iron-john-hawk-the-shards-of-power/
[redump]: http://redump.org/disc/125677/
[iausa]: https://archive.org/details/iron-john-hawk-the-shards-of-power-usa
[box1]: https://archive.org/download/iron-john-hawk-the-shards-of-power-pc/iron-john-hawk-cover1.jpg
[box2]: https://archive.org/download/iron-john-hawk-the-shards-of-power-pc/iron-john-hawk-cover2.jpg
[tvt]: https://tvtropes.org/pmwiki/pmwiki.php/VideoGame/IronJohnHawkTheShardsOfPower
[la]: https://opengovus.com/los-angeles-business/0000343125-0001-1
[lutris]: https://lutris.net/games/iron-john-hawk-the-shards-of-power/
[yt]: https://www.youtube.com/watch?v=MoofOd61yn8
[kh]: https://downloads.khinsider.com/game-soundtracks/album/iron-john-hawk-the-shards-of-power-windows-gamerip-1998
