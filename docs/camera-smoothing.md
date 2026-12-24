# Camera

## The original (`0x42a910`)

| | |
|---|---|
| Position | whole pixels, new once per step (14.4 a second) |
| Follows | the hero, or up to three objects that a script names. Those within one view of each other are kept in the picture together |
| Middle | the hero stands at half of the width and two thirds of the height |
| Limits | the map, and the outline of its used cells: borders push the view away gradually |
| Dead zone, easing | none. The camera moves exactly as far as the hero |
| Scenes | scripts set the position directly, often a tenth of the remaining way per step |

## Settings

They work in Enhanced only.

| `graphics.camera` | Effect |
|---|---|
| `original` | the steps of the original |
| `smooth` (default) | positions between two steps, in steps of a window pixel |
| `pixel-perfect` | the same, but always on whole game pixels |

`graphics.camera_smoothing` (0 to 100, default 0) adds easing: the picture follows the program's camera with a time constant of up to 0.35 seconds. It stays
within a tenth of the height of the view (40 game pixels) and does not swing past its target. It depends on time, not on the number of pictures, so it looks the same at every rate.

A distance of more than 160 pixels in one step is a cut and is shown as one.

## What it cannot change

Only the drawing uses the smoothed position. The program's camera, which scripts and enemies depend on, is not touched
([widescreen.md](widescreen.md#two-cameras)). Figures, shadows and masks move with the map, because all of them are placed from the same position.

At the leading edge a strip of map can be needed that the program has not drawn in this step. Tiles seen before are kept for that; a tile that was never drawn is
black for less than a step.

## Checked

| Check | Result |
|---|---|
| Interpolation, clamping and easing | read in `src/app/scene_view.cpp` |
| Even movement at 30, 60, 120, 144 and 240 Hz | UNVERIFIED |
