# Shadows

## The original

Shadows of figures are separate 1-bit images in the animation files, one for each frame, drawn by the artists. Shadows of scenery are painted into the map.

- A shadow lies at the x and y of its object on the floor below it: the highest solid area under the object's middle that is not above it (`0x410130`). When the hero jumps, the shadow stays.
- It halves the colours below it. Two shadows on top of each other are darker.
- It takes its place in the drawing order like a figure, so masks of the map cover it.
- Scripts can switch it off (`ShadowDisabled`).

## Settings

They work in Enhanced only and use the same images at the same places.

| Setting | Values | Effect |
|---|---|---|
| `graphics.shadows` | `original`, `soft` | `original`: contour enlarged like that of the figures. `soft`: blurred |
| `graphics.shadow_softness` | 0 to 100, default 50 | radius of the blur, 0.8 to 4.8 game pixels |
| `graphics.shadow_opacity` | 0 to 100, default 100 | 100: as dark as in the original |
| `graphics.contact_shadows` | 0 to 100, default 0; presets 20 or 30 | extra darkness under the feet |

A contact shadow is a soft ellipse, 0.55 times as wide as the figure and at most 60 pixels. It fades with the height above the floor and is gone at 40 pixels. Translucent figures have none.

## Limits

- A shadow is flat. At the edge of a platform it lies on the floor under the middle of the figure and can stick out over the edge, as in the original.
- Direction and shape do not follow the lights of the level or of shots; the images are fixed.
- Two shadows still add up. The original does that too.
- A soft shadow reaches a few pixels under masks and figures beside it, by the radius of the blur.

## Checked

| Check | Result |
|---|---|
| Place of the shadows | taken from the calls of the original, not worked out by us |
| Pixels of the original shadows | SKIPPED in the scene check, because the routine swaps pixels ([rendering-analysis.md](rendering-analysis.md#images-and-blending)) |
| Four damaged shadows on the disc | drawn like the original, cut at their edge |
