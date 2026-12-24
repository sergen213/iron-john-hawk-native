# Figures, objects and shadows

How images with transparent parts are enlarged. The algorithms for colours are in [background-upscaling.md](background-upscaling.md).

## Material

GAV pictures hold runs of palette indices with 5-bit colours. A pixel is visible or not; there are no half-transparent pixels and no
key colour in the data. All 17351 frames of the 444 readable animations consist of one picture, so there are no joints inside a figure.
Shadows are separate 1-bit masks.
The figures are rendered 3D models with soft shading, not hand-drawn pixels. Many have a dark rim: it is part of the drawing and stays.

## Colours

1. Colours of visible pixels grow four pixels into the transparent area, ring by ring, as the mean of their neighbours. The filters then
   never meet a foreign colour, which has the same effect as filtering premultiplied colours. What a file stores under transparent pixels
   has no influence (tested).
2. Colour steps are smoothed as for the map, using visible pixels only.
3. The chosen algorithm enlarges the colours.
4. The result has straight alpha. Colours reach one source pixel past the contour, so bilinear sampling finds no fringe; beyond that
   everything is 0.

## Contour (`smooth_edges`)

The mask becomes a field, +0.5 inside and -0.5 outside, and is blurred over 5 pixels. Every source pixel then has to stay on its side of
zero, so nothing thin disappears and no gap closes. The contour runs where the field crosses zero and is one output pixel wide.
Inside and outside are treated alike, which keeps the size:

| Measured, factor 4 | Visible area against the original |
|---|---|
| 67 frames of the game, median | 99.85 % |
| largest | 100.2 % |
| sparks and small flames, 68 to 88 pixels | 87 to 91 % |
| disc, ellipse, slanted bar, ring (synthetic, all factors) | within 1 % |
| line of single pixels (synthetic) | within 8 % |

Single pixels become small dots with cut corners, which explains the small flames.

- The result has exactly `factor` times the size of the source, so origin, feet and weapons stay in place.
- The same pixels give the same result wherever they are in the picture (tested with shifted copies). Frames that share parts share
  their enlarged form, and nothing flickers that did not change in the original.
- Collisions use the original's own data and are not touched.
- Without `smooth_edges` alpha is the original mask in blocks.

Shadows go through the same steps. Their edge is as wide as a source pixel, and the renderer may blur them further.

Scenery masks get the same contour. Where two masks touch along a slanted line, each covers about half of the pixels on the line, so up
to a quarter of a hidden figure can shine through along one output pixel. Vertical and horizontal joints are not affected.

## Which algorithm

xBRZ is made for drawn pixels with few colours. On these shaded figures it makes flat facets, clearly visible on hats, sleeves and
skin. EASU keeps the shading round and the inner edges clean; Lanczos is softer with jagged inner edges. Recommended default: **`sharp`**.
Compared on a person, an insect, a monster, explosions, bats and flames, also frame by frame.

## Limits

- Pictures with 16-bit runs (87 in 7 files, for example the barrel) are read as the capture in `src/scene` reads them, as RGB565. Their
  colours only look right as RGB555. No run of the game has shown one yet, so it is UNVERIFIED what the original displays.
- `Objects\FISHMON\BHT.GAV` cannot be parsed (it names a shadow it does not have) and is not prepared in advance.
