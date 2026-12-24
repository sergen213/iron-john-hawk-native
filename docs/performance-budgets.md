# Performance budgets

Targets. Measurements are in [PERFORMANCE.md](../PERFORMANCE.md).

## Time for one picture

| Rate | 30 | 60 | 90 | 120 | 144 | 165 | 240 |
|---|---|---|---|---|---|---|---|
| ms | 33.33 | 16.67 | 11.11 | 8.33 | 6.94 | 6.06 | 4.17 |

## 3840x2160 at 240 Hz, graphics processor

| Part | Budget |
|---|---|
| Map | 0.55 ms |
| Figures | 0.40 ms |
| Light and shadows | 0.90 ms |
| Scaling and filtering | 0.75 ms |
| Colour, sharpness | 0.45 ms |
| Display | 0.20 ms |
| Reserve | 0.92 ms |
| **Together** | **4.17 ms** |

All parts go through the same shader and mostly the same batch, so we measure the sum and not each line. The parts can be judged by switching settings off.

## Processor

| Work | How often | Limit |
|---|---|---|
| Step of the original program | 14.4 a second | small; it was made for a Pentium |
| Capture of the scene | once per step | below 5 ms, so that the picture is ready within the 10 ms that the presentation waits |
| Composing a picture | once per picture | below 1 ms |
| Uploading enlarged images | spread out | 24 MiB per picture; one larger image may exceed it |
| Enlarging | up to 6 threads with low priority | never waited for |

## Memory

| | Limit | Source |
|---|---|---|
| Textures of a level | 1 GiB, then the ones unused for longest go, down to 768 MiB | `kTextureBudget` in `src/app/scene_view.cpp` |
| Enlarged images waiting in main memory | 256 MB | `src/enhance/service.h` |
| Cache on disk | none; 1.4 to 4 GB for the whole game | [enhancement-cache.md](enhancement-cache.md) |

## Rules

- Draw only when something has changed. In Classic that is at most 14.4 times a second plus menus.
- No work on the disk, no decoding and no waiting on the main thread while playing.
- A claim about speed needs a number, the command, the computer, and the load of the machine at that time.
