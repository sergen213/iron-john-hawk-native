# Level compatibility

The facts in the first table come from the level files of the user's copy, read with `ijh-resources inspect` and `list`. The second table is for play
tests. Its columns stay UNVERIFIED until somebody has played that part and written down how.

- **Title**: the name on the loading picture of the level. Levels without such a picture show no name; their folder name stands in brackets.
- **Map**: size in tiles, then in pixels. Tiles are 640x400, or 640x480 in 401, 403 and 701. Not every cell of a map is used.
- **Start**: position of the hero in the level file (x, y on the floor, z height). When he comes from another level, the control script of the level
  moves him to that entrance.
- **Areas**: solid / trigger / light areas in the ARM file. **Paths**: way points for walking characters.
- **Lights**: point lights in the level file. Scripts add more while the game runs (explosions, muzzle flashes, blood, geysers).
- **Ambient**: brightness of objects outside of light areas, red green blue; one number if they are equal. The pictures of the map are not changed.
- **Exits**: levels that the scripts of this level load with `NEWLEVEL`. Starting at 101, the exits reach all 22 levels.

| Id | Title | Folder under `LEVELS` | Map | Start | Objects | Areas | Paths | Lights | Ambient | CD track | Exits |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 101 | South Beach | `1BEACH\BEACH` | 5x8, 3200x3200 | 672, 792, 230 | 90 | 131 / 10 / 7 | 109 | - | 1 | 2 | 102, 103 |
| 102 | (CAVEPOS) | `1BEACH\CAVEPOS` | 8x6, 5120x2400 | 4132, 1817, 300 | 19 | 88 / 2 / 0 | 70 | 2 | 0.01 | 9 | 101 |
| 103 | (SHIP) | `1BEACH\SHIP` | 6x6, 3840x2400 | 913, 683, 150 | 53 | 112 / 0 / 0 | 44 | 4 | 0 | 10 | 402, 101, 104 |
| 104 | (BKBEACH) | `1BEACH\BKBEACH` | 3x3, 1920x1200 | 1533, 1143, 0 | 8 | 33 / 0 / 1 | 7 | - | 0.01 | 2 | 103, 201 |
| 201 | The Cliff | `2CLIFF\CLIFF` | 6x6, 3840x2400 | 1040, 2846, 550 | 40 | 155 / 0 / 9 | 0 | - | 0.9 | 9 | 104, 301 |
| 301 | The Desert | `3DESERT\DESERT` | 6x6, 3840x2400 | 1243, 1970, 20 | 39 | 124 / 5 / 1 | 8 | - | 1 | 5 | 302 |
| 302 | Underworld | `3DESERT\SUBWORLD` | 4x3, 2560x1200 | 248, 1360, 400 | 32 | 34 / 15 / 0 | 0 | 3 | 0.7 | 6 | 303 |
| 303 | (SCRPTMPL) | `3DESERT\SCRPTMPL` | 7x6, 4480x2400 | 156, 2808, 450 | 41 | 79 / 15 / 1 | 17 | 7 | 0.35 | 4 | 302, 304 |
| 304 | (WRATHPK) | `3DESERT\WRATHPK` | 4x1, 2560x400 | 200, 590, 410 | 13 | 46 / 1 / 0 | 0 | - | 1 | 3 | 303, 401 |
| 401 | The Jungle | `4JUNGLE\JUNGLE` | 4x2, 2560x960 | 148, 548, 300 | 24 | 56 / 0 / 0 | 57 | - | 1 | 2 | 402 |
| 402 | Burial Maze | `4JUNGLE\BURIAL` | 6x7, 3840x2800 | 2154, 1840, 200 | 54 | 170 / 0 / 0 | 99 | - | 1 | 8 | 501, 403 |
| 403 | (SWAMP) | `4JUNGLE\SWAMP` | 8x3, 5120x1440 | 146, 624, 340 | 46 | 142 / 1 / 0 | 28 | - | 0 | 10 | 501, 402 |
| 501 | Lemurian Temple | `5TEMPLE\LTEMPLE` | 8x7, 5120x2800 | 411, 2414, 100 | 132 | 100 / 4 / 8 | 35 | - | 0.5 | 6 | 103, 403, 502 |
| 502 | (TRAP) | `5TEMPLE\TRAP` | 6x8, 3840x3200 | 309, 2101, 300 | 85 | 121 / 0 / 12 | 0 | - | 0.6 | 4 | 501, 601 |
| 601 | Nazi Fortress | `6NAZI\FACTORY` | 6x6, 3840x2400 | 2530, 2483, 280 | 45 | 127 / 0 / 0 | 44 | - | 1 | 5 | 602, 701 |
| 602 | (LAB) | `6NAZI\LAB` | 5x5, 3200x2000 | 2675, 950, 300 | 66 | 113 / 4 / 0 | 58 | 20 | 0.4 | 9 | 601, 603 |
| 603 | Nazi Bridge | `6NAZI\BRIDGE` | 6x5, 3840x2000 | 40, 1763, 235 | 28 | 106 / 0 / 0 | 62 | - | 1 | 3 | 604, 602 |
| 604 | (ARCHIVE) | `6NAZI\ARCHIVE` | 3x3, 1920x1200 | 150, 417, 0 | 16 | 44 / 0 / 0 | 20 | - | 1 | 5 | 603 |
| 701 | Mt. Diablo | `7DIABLO\MTDIABLO` | 7x5, 4480x2400 | 848, 2800, 1950 | 18 | 58 / 15 / 2 | 0 | - | 1 | 3 | 801 |
| 801 | The Keep | `8KEEP\KEEP1` | 6x7, 3840x2800 | 542, 1077, 147 | 71 | 154 / 2 / 0 | 9 | 11 | 0.4 | 4 | 802 |
| 802 | (KEEP2) | `8KEEP\KEEP2` | 4x5, 2560x2000 | 1300, 1225, 0 | 27 | 106 / 0 / 0 | 38 | - | 1 | 10 | 801, 803 |
| 803 | (EBEACH) | `8KEEP\EBEACH` | 2x2, 1280x800 | 641, 185, 0 | 14 | 23 / 1 / 0 | 0 | - | 1 | 8 | 802 |

## Files

Every level needs these files. All of them are in the archive that has the name of the folder, for example `LEVELS\1BEACH\BEACH.GOB`.

| File | Contents |
|---|---|
| `LEVEL.Y` | Compiled level description. The program asks for `LEVEL.TXT`, which is not on the disc |
| `LEVEL.SIZ` | Memory size for the loading bar |
| one `*.ARM` | Areas, masks, light areas, way points |
| `*.TGA` | Tiles of the map, and the loading picture of the levels that have a title |
| `LC_*.X` | Control script of the level: entrances, exits, events |
| `*.GAV`, `*.X`, `*.RLE` | Animations, scripts and shadows that only this level uses |

They also use `OBJECTS.GOB` (hero, inventory, common characters), `SCRIPT.GOB` (global procedures), `MISC.GOB` (screens), and the folders `SOUND`,
`VIDEOS` and `MUSIC`. `ijh-resources verify-references` finds all of them, with one exception: the scripts name nine movies that this disc does not
have (`CHAM`, `DECAP`, `DIE`, `EXPLODE`, `FALL1`, `NEWS`, `PILEUP`, `PIRAN1` and `SNOW.SMK`). Eight of them belong to `CUTAWAYS.X`; `DIE.SMK` is
also named in 601 (`WALLGUN.X`) and `FALL1.SMK` in 803 (`GREATINQ.X`).

## Play tests

PASS in the first four columns comes from automatic runs of every level, not from playing it: started directly, walked, turned and shot for some seconds. Pictures and
game state equal the original's under Wine at the start and in several steps of each level ([visual-reference.md](visual-reference.md)), and the composed picture
equals the game's own pixels (`--check-scene`). These runs were made up to version 0.1.2. The other columns need somebody who plays the level.

The native port was run with recorded input in all 22 levels on 2026-12-26: the state after every compared step equals the original's
([testing.md](testing.md#comparison-with-the-original)).

| Id | Loading | Start | Background | Sprites | Collision | Enemies | Objects | Audio | Triggers | Exits | Completion | Remaining problems |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 101 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 102 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 103 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 104 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 201 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 301 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 302 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 303 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 304 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 401 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 402 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 403 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 501 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 502 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 601 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 602 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 603 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 604 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 701 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 801 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 802 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |
| 803 | PASS | PASS | PASS | PASS | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | UNVERIFIED | |

Also to be tested, all UNVERIFIED: new game, death of the hero, saving and loading inside a level, state of a level after coming back, final sequence
and credits.
