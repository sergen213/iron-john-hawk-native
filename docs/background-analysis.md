# Backgrounds

| | |
|---|---|
| Material | paintings of rendered scenes in tiles of 640x400 or 640x480 pixels, 16 bits |
| Layers | one. No parallax, no second picture, no animated tiles |
| Size of a map | 2x2 tiles (1280x800, level 803) to 8x7 tiles (5120x2800, level 501); list in [level-compatibility.md](level-compatibility.md) |
| Holes | cells without a tile. The outline of the used cells limits the camera (`0x429de8`) |
| Depth | none stored. Heights come from the areas of the ARM file |
| Light | painted in |

A point (x, y, z) of the level appears on the map at **(x, y - z)**. Tiles are drawn by `0x42b590`; the names of the files are in `LEVEL.Y`. Scripts
can exchange a tile (operation `SETTILE`), for example after something was destroyed.

## Foreground

What stands in front of figures is no separate layer. An area can have a mask, a set of pixels of the map. When an object stands
behind the area or below its upper side, the program copies these pixels of the map over the object. 1189 of the 2238 areas have a mask.

Conditions in `0x40e004`, for each entry of the drawing list and each solid area with a mask:

1. The object is lower than the upper side of the area.
2. Its y is not in front of the area's front edge. Between back and front edge, the outline decides (`0x40dea4`).
3. Its picture touches the rectangle of the mask.

The enhanced picture does the same: `src/scene/capture.cpp` cuts the mask out of the map and notes which sprite it covers. Its pixels are enlarged
together with the map around them, so no seam can show ([background-upscaling.md](background-upscaling.md)).

## What the material allows

| Wish | Possible? |
|---|---|
| Show more of the map | yes, maps are larger than the picture: [widescreen.md](widescreen.md) |
| Sharper picture | enlarging only; no version with more pixels exists on the disc |
| Colours with more than 5 or 6 bits | not in the data. Steps in slow gradients are smoothed while enlarging |
| Real relighting | no: no normals, no depth, no picture without light |
| Pixels beyond the edge of a map | no, and we do not invent any |
