# Known issues

## Ours

| Issue | Effect | How we know |
|---|---|---|
| Enhanced shows everything 69 ms later than Classic | Aiming feels a little slower | by design ([docs/timing-analysis.md](docs/timing-analysis.md)) |
| Wide picture: enemies at the sides cannot be hit yet, creatures can appear inside of the picture | The original's rules count the original's view | by design ([docs/widescreen.md](docs/widescreen.md)) |
| New light passes through walls | Visible near shots beside a wall | the map has no depth |
| Up to a quarter of a hidden figure can shine through where two foreground masks meet along a slanted line | One pixel wide | [docs/sprite-enhancements.md](docs/sprite-enhancements.md) |
| Films in Enhanced can lose pictures on a slow processor | Less smooth films | reading of the code, not measured |
| The cache of enlarged pictures has no size limit | Up to 4 GB; can be cleared in the launcher | [docs/enhancement-cache.md](docs/enhancement-cache.md) |
| The full licence texts of FSR 1 (MIT) and rardecode (BSD) are missing in the packages | Must be added before a release | `packaging/licences/compiled-in` |

## The original's

They are part of the game, and we leave them as they are.

| Issue | Effect |
|---|---|
| Nine films are missing on the disc | The game goes on without them, also when the hero dies |
| "End the game" in the inventory asks nothing | Save first |
| More than 16 sounds at once | Further ones are not played |
| Keys shorter than a step are lost | Solved: we hold them until the game has seen them |
| Four damaged shadows, one damaged shadow table | Cut shadows, or none |

## Limits

- Only the program of the 1998 disc runs.
- x86-64 only.
- 14.4 animation drawings a second.
- Not tried: AMD and Intel graphics, Steam Deck, real controllers, real CD drives. See [COMPATIBILITY.md](COMPATIBILITY.md).
