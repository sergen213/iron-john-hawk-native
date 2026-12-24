# Enlarging the pictures

The enhanced picture is composed from the game's own images, enlarged 2, 3 or 4 times on the CPU (`src/enhance/enlarge.h`).
This page covers the algorithms and the map; figures and shadows are in [sprite-enhancements.md](sprite-enhancements.md), storage in
[enhancement-cache.md](enhancement-cache.md). The files of the game are never changed.

## Material

Map tiles are 640x400 or 640x480 paintings of rendered scenes, stored with 5 bits per colour channel. There is no regular dithering.
The reduction left patches of wrong tint, visible steps in slow gradients, and texture lines that are only one step darker than their
surroundings.

## Steps

1. **Colour steps.** Each pixel moves towards the mean of the neighbours within 3 pixels that differ by at most one step. A channel
   may move by half a step, because the reduction cannot have done more. Brightness may move by 0.15 of a step: with the full half
   step the thin lines on metal plates and walls faded away.
2. **Enlargement**, one of:

| Setting | Method |
|---|---|
| `smooth` | Lanczos, 3 lobes, limited to the range of the nearest pixels, so it cannot ring |
| `sharp` | After AMD FSR 1: EASU, which stretches its filter along edges, then RCAS at half strength. RCAS is limited to the values around the pixel, the original is not |
| `xbrz` | The rules of xBRZ, which draws lines and curves between areas of equal colour |

`off` repeats pixels.

## Seams

The filters read up to 6 pixels past the edge of a tile. `enlarge()` takes the neighbouring map pixels as `context`, and tiles made that way
are equal, bit by bit, to parts of the enlarged whole map (tested for every algorithm and factor). `LevelArt` and `LevelArts` cut
tiles with their surroundings from the level files. Scenery, the parts of the map that cover figures, goes through the same steps with the
same surroundings; its colours do not depend on its mask and equal those of the map behind it.

Four tiles of the game appear in different surroundings under one key. They are enlarged without context, with repeated edge pixels.

## Which algorithm

Compared by eye on crops of eight levels, enlarged 4 times and shown at 4 to 8 times.

| | Diagonal edges | Fine texture | Slow gradients |
|---|---|---|---|
| `smooth` | steps stay visible | most natural | good |
| `sharp` | clean | slightly painted look in noise such as foliage | good |
| `xbrz` | clean | turns into small flat patches | patches |

Default for the map: **`sharp`**. Painted text on pictures also looks best with it.
Images of the display (health bar, icons, 1-bit text) always use xBRZ: it keeps straight bars and letters hard, where the others blur
them by half a pixel.

## Speed

Ryzen 7 5700X3D, one thread, CPU time, best of three runs. Other builds kept all cores busy, so an idle machine is faster. Tiles are
640x400; the numbers are millions of finished pixels per second.

| Factor | `smooth` | `sharp` | `xbrz` | `sharp`, time per tile |
|---|---|---|---|---|
| 2 | 63 | 40 | 24 | 26 ms |
| 3 | 114 | 51 | 47 | 45 ms |
| 4 | 215 | 62 | 88 | 66 ms |

Figures reach 60 to 110 % of that because they are small. The loops exist for SSE2 and AVX2; both give the same bits, so a cache fits
every computer.

## Limits

- No method adds detail. Learned upscaling is not included.
- The choice of defaults is the judgement of one viewer on still pictures and short frame sequences, not of a blind test.
- Filtering works on the stored colour values, not in linear light.
- Films and menus are not enlarged here; the window scales them.

## Origin of the code

`kernels.inc` is written after `ffx_fsr1.h` (MIT, © 2021 Advanced Micro Devices, Inc.). `xbrz.cpp` is a rewrite of the rules of xBRZ
(GPL-3.0, © Zenju). Both files carry the notices.
