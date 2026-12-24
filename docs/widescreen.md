# Wide picture

The original shows 640x400 pixels of the map, 16:10. The maps are much larger (1280x800 to 5120x2800), so a wider window can show more of them without
stretching.

| `display.aspect` | Width in game pixels | Remark |
|---|---|---|
| `original` | 640 | Classic |
| `16:9` | 712 | |
| `21:9` | 952 | 64:27, the real ratio of these monitors |
| `32:9` | 1424 | the widest |
| `auto` | that of the window, 640 to 1424 | all enhanced presets |

The height is always 400. The width is a multiple of 8, chosen when the game starts.

## How it works

The program takes its size from a table of video modes. `src/game/view.cpp` changes the width there; tiles, clipping and text follow by
themselves. Four instructions that count on 640 are corrected, four that let the pointer go beyond the 640 pixels of a menu page, and in `src/scene/capture.cpp` one that takes the width of a tile for that of the screen.

| Part | In a wide picture |
|---|---|
| Map | shows more on both sides, never anything outside of it |
| Map narrower than the picture | shown whole, in the middle (Enhanced) |
| Health, weapon, ammunition | left upper corner, as in the original |
| Centred texts | middle of the wide picture |
| Main menu | fills the window: its plain right side goes on to the edge. At 4:3 and 5:4 its height is stretched, as on the monitors of 1998 (Enhanced) |
| Inventory, loading pictures | original proportions, in the middle; beside them the edges of the page go on, soft and darker (Enhanced) |
| Films | original proportions, in the middle, black beside them |
| Windows that are narrower than 16:10 | the same above and below; a level has black bars there |

## Two cameras

The scripts read position and size of the view, and the game depends on it:

- Enemies outside of the view cannot be aimed at and cannot be hurt.
- Generators create enemies outside of the view, and lost enemies are put home when nobody sees it.
- Some scenes move the camera to a place and wait until it is there. The camera stops at the edge of the map, and a wide one stops earlier. In level 304
  two scenes would never have gone on in 21:9 and wider without a key press.
- Loudness is worked out from the middle of the view.

For that reason the program keeps its own camera, 640 pixels wide, for scripts, simulation, sounds and saved games. After it has been placed, a
wide camera around the same middle takes its place, moved where the map ends. It is there only while the picture is drawn. So aiming, enemies
and scenes are the same in every width.

Scripts that draw the display see the wide camera, because their pictures have to fit to it. The display scripts of all 22 levels were read for
uses that also change the game. There is one: `ROACH.X` sets the camera when its scene is skipped. A position that a script sets while the display is
drawn is therefore kept for the game's own camera.

## Differences that remain

- You see enemies at the sides that cannot be hit yet, and creatures can appear or disappear inside of the wide picture. In 16:9 the strip is 36 pixels
  on each side, in 21:9 156, in 32:9 392.
- Near the edge of the map the hero stands farther from the middle than in the original.

## Checked

| Check | Result |
|---|---|
| All 22 levels looked at in 16:9 | PASS, before the two cameras were introduced |
| `--check-scene` for 101, 304, 403, 604 and 802 in 16:9 and 21:9 | PASS, before the two cameras were introduced |
| The same with two cameras | UNVERIFIED |
| Playing the scenes of level 304 in 21:9 | UNVERIFIED |
| A real monitor with 32:9 | UNVERIFIED |
