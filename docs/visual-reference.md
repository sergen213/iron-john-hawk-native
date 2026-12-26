# Visual reference

Pictures of the original program under Wine compared with pictures of `ijh-native` (Classic) at the same step of the same input. How both programs
are brought to the same step is in [reference-baseline.md](reference-baseline.md). The pictures were made up to version 0.1.2, before the rewrite.

**Result:** all 162 pictures are equal in every pixel. There are no known differences.

## How pictures are compared

- The reference is the content of the 640x400 X screen that the original fills. Ours is the picture from the `shot` command of a test script. Both
  are saved without loss.
- `scripts/compare-shots.py` compares the RGB565 values that the game draws, without tolerance. The way a screen widens them to 24 bits is no
  difference.
- For a picture that differs it prints the share of different pixels, their box, the largest step, the structural similarity (SSIM), and the share in
  each ninth of the screen.
- Equal pictures have 0 different pixels and an SSIM of 1.

## Results

| Scenario | Pictures | Shows | Different pixels | Result |
|---|---|---|---|---|
| `film` | 5 | intro film, pictures 1, 31, 91, 191 and 391 | 0 | PASS |
| `menu` | 7 | main menu, three marked entries, options page with a moved slider | 0 | PASS |
| `credits` | 3 | credits after 100 and 300 lines, menu | 0 | PASS |
| `loading` | 1 | loading screen of the first level | 0 | PASS |
| `load` | 5 | page of the saved games, the loaded level with countdown, a message | 0 | PASS |
| `stand` | 5 | first level at steps 0, 9, 29, 99 and 299 | 0 | PASS |
| `walk` | 10 | walking, turning, rolling, running, jumping, behind foreground objects | 0 | PASS |
| `shoot` | 4 | firing, muzzle flash, ammunition display | 0 | PASS |
| `death` | 7 | health bar in all colours, hurt and death animations | 0 | PASS |
| `save` | 7 | inventory, save dialog with typed name and small pictures, load dialog | 0 | PASS |
| `level-101` to `level-803` | 108 | all 22 levels: start, walked, fired, back, end. 402 and 701 have four, because the hero dies | 0 | PASS |
| Enhanced profile, game picture before enlargement | 38 | `walk`, `death`, `shoot`, `save`, `level-302`, `level-502` | 0 | PASS |

Not compared:

| What | Result |
|---|---|
| The window itself: scaling, colours on a screen, effects of the Enhanced profile. There is no reference for the last one | UNVERIFIED here |
| Films other than the intro and the death film; places in the levels that the scenarios do not reach | UNVERIFIED |
| The original on Windows 95 or on its graphics cards. Wine is the only reference | UNVERIFIED |

The pictures belong to the game, so they stay in `.local/Reference/captures/<scenario>/wine` and `/ours` and are never published.
