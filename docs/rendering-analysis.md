# Rendering

## The original

DirectDraw 2, full screen, 640x400 with 16 bits (RGB565), one back buffer. The table at `0x4470b0` also has 640x480, 800x600 and 1024x768; the game always
uses the first entry. Everything is drawn by the processor into locked surfaces. There is no 3D and no hardware blending.

A picture of a level:

1. **Map**: the visible tiles, one layer ([background-analysis.md](background-analysis.md)).
2. **Objects and shadows**: collected in a list and sorted by their y on the floor (`0x410124`). Objects that stand on an area
   with a mask are then moved in front of or behind it.
3. After each entry the **masks** of areas in front of it paint the map again over it (`0x40e004`, `0x401b64`).
4. **Display**, drawn by scripts.

Steps 1 to 3 do not draw at once. Every image becomes runs of pixels per row, hidden parts are removed, and only then the visible pieces are
written (`0x4315e4`, `0x431744`).

### Images and blending

The blitter `0x430960` takes a position, an image and optional effects: mirrored, translucent, a colour table, and one row in another
colour for the teleport effect. Types of images: [resource-formats.md](resource-formats.md#sprite-pictures).

| Kind | Per channel | Address | Used for |
|---|---|---|---|
| Opaque | image | - | most things |
| Half | mean of image and ground | `0x4026cc` | a few objects, for example a ring of fire |
| Add | sum, limited to white | `0x402728` | flames, explosions, and figures that fade in or out |
| Shadow | half of the ground | `0x4027dc` | shadows |

Two oddities. The shadow routine swaps the first pixels of a run in pairs. The adding routine works in pairs too and is one pixel off at both ends of
a run. Both depend on where runs begin, and so on everything drawn later.

Palettes have 5 bits per channel. In RGB565 the lowest bit of green stays 0.

### Light

Only objects are lit, each as a whole with one colour per channel; see [lighting.md](lighting.md). The light in the map is painted.

## Our picture

| | Classic | Enhanced |
|---|---|---|
| Source | the finished picture of the program | the images it draws, composed again |
| Size | 640x400, scaled to the window | the whole multiple of 400 rows that is not smaller than the window, then reduced to it |
| Movement | 14.4 steps a second | positions between two steps |
| Menus, films, loading pictures | as they are | enlarged as a whole, otherwise as they are |

Both use one canvas with Vulkan or OpenGL behind it (`src/renderer/canvas.h`). `auto` tries Vulkan first. Scaling of a finished picture:
`nearest`, `smooth` (exact area, sharp pixels without uneven widths) and `integer` (whole multiples with a border).

### Capture of a scene

The drawing code of the game (`src/port/drawing.cpp`) tells `src/scene/capture.cpp` about tiles, images, cut-outs of the map and the display. For each
picture it notes

- tiles, sprites, shadows and cut-outs of the map, with position, blending, mirroring, brightness and object number,
- point lights, ambient colour and camera,
- the display: the pixels that differ before and after the scripts have drawn it.

Images are recognised by a hash of their contents. The game itself draws as before, so capturing cannot change the game.

### Check

`--check-scene` draws the list again in software and compares every pixel with the game's back buffer. Left out are the last row and the
rectangles of shadows and added images, because of the oddities above.

| Run (headless, `--level N`, walking, turning and shooting; on 2026-12-23) | Pictures | Equal |
|---|---|---|
| All 22 levels, 640 pixels wide | 3653 | 3653 |
| 101, 304, 403, 604, 802 in 16:9 and 21:9 | 1873 | 1873 |

The wide runs were made before the camera of the wide view was separated from that of the game ([widescreen.md](widescreen.md)).

### Limits

- The display is found by comparing pictures. A pixel of the display that has the colour of the world behind it is recognised only if it was
  part of the display one picture before.
- The enhanced picture does not repeat the two oddities of the blending routines.
