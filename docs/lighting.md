# Light and colour

## The original (`0x410130`)

The map has its light painted in and is never lit. Objects are lit as a whole: one brightness for red, green and blue, by which their palette is
multiplied. For each channel, from 0 to 255:

*light = 255 - product of (255 - x)*, over all of these x:

| x | From |
|---|---|
| Ambient | the level, or the first light area the object is in |
| Own brightness | `RED`, `GREEN`, `BLUE` of the object |
| Each point light | colour x range / (range + distance), up to a distance of 5 ranges |

There are 32 point lights. 16 of the 22 levels have none of their own; scripts add some for shots, explosions and geysers. So in the original a rocket lights up a figure, but not
the ground it stands on.

## Enhanced

Figures keep exactly the light of the original. New is that short-lived lights also reach the map (`src/app/scene_view.cpp`):

| Light | Source |
|---|---|
| Point lights that a script has made | position, colour and range of the original |
| Images that are added to the picture: flames, explosions | mean colour, range from the size of the image |
| Bright opaque flashes | the same, during their first four steps |

The map is drawn once more on top of itself, multiplied by the light: *map colour x light x falloff*. The falloff is that of the original, brought to zero at five ranges. Dark parts
of the painting stay dark, and nothing is lit twice, because

- **the level's own lights are left alone**: the painter has already put them into the map,
- an image near a point light does not add a second one.

| `graphics.lighting` | Strength |
|---|---|
| `off` | as in the original |
| `low`, `medium`, `high` | 0.35, 0.55, 0.8 |

At most twelve lights at a time. A light that ends fades within one step.

### Limits

- The painting has no depth. Light passes through walls; the short range keeps this small.
- No light of its own for masks and floor: both get the same.
- This is a picture effect and no ray tracing.

## Colour

| Setting | Range | Neutral |
|---|---|---|
| `display.gamma`, `display.contrast` | 0.5 to 2 | 1 |
| `display.saturation` | 0 to 2 | 1 |
| `display.sharpness` | 0 to 100 | 0 |

They are applied once, while the finished picture is copied to the window, and work in Classic too. Sharpening is limited to the values around a pixel, so it cannot make bright rims.

Blending happens on the stored values, not in linear light: the original does it that way, and its shadows and flames are made for it. Values are taken as sRGB. There is no HDR output
([reason](architecture-decisions.md#7-no-hdr-output)).

## Checked

| Check | Result |
|---|---|
| Light of figures | PASS: equal to the original for every pixel of the scene check, except in the rectangles of shadows and added images |
| Light on the ground | looked at by the developer in single scenes; no reference exists, because it is new |
