# Performance

All numbers were measured while the machine was busy with other work (load 45 to 90 on 16 threads). They are lower limits, vary from run to run and do not show which preset is
faster; the slowest pictures say more about the load than about the program. Measurements on an idle machine are still missing.

## How to measure

```sh
ijh-native --benchmark 30 --preset ultra --borderless --renderer vulkan
```

It starts in level 101, draws as fast as possible without waiting for the monitor, and prints averages, the slowest pictures, processor time and memory. Write down computer, driver, size of
the window, version, and the load of the machine.

## Window pictures per second

Ryzen 7 5700X3D, GTX 1080 Ti (driver 580), CachyOS, invisible desktop, preset Ultra, 8 seconds, 2026-12-23.

| Window | Vulkan | OpenGL |
|---|---|---|
| 1920x1080 | 1189 | 686 |
| 3840x2160 | 726 | 374 |

Every preset, Vulkan, 2026-12-24, 8 seconds each:

| Preset | Window | Average, pictures a second | Median ms | 99 % ms | Memory MiB |
|---|---|---|---|---|---|
| Classic | 1920x1080 | 222 | 4.676 | 10.137 | 154 |
| Classic | 2560x1440 | 498 | 1.399 | 9.069 | 155 |
| Classic | 3840x2160 | 418 | 1.803 | 8.103 | 154 |
| Low | 1920x1080 | 356 | 1.752 | 16.503 | 166 |
| Low | 2560x1440 | 428 | 1.251 | 10.855 | 166 |
| Low | 3840x2160 | 218 | 3.615 | 28.037 | 166 |
| Medium | 1920x1080 | 470 | 1.208 | 12.355 | 260 |
| Medium | 2560x1440 | 440 | 1.872 | 9.959 | 302 |
| Medium | 3840x2160 | 116 | 6.818 | 105.248 | 293 |
| High | 1920x1080 | 396 | 2.207 | 9.573 | 457 |
| High | 2560x1440 | 311 | 2.413 | 17.496 | 357 |
| High | 3840x2160 | 316 | 2.269 | 17.692 | 337 |
| Ultra | 1920x1080 | 722 | 0.734 | 5.377 | 552 |
| Ultra | 2560x1440 | 422 | 1.864 | 9.797 | 551 |
| Ultra | 3840x2160 | 275 | 2.905 | 10.872 | 542 |

The game itself always makes 14.4 steps a second.

## Processor use

In level 101 at 60 pictures a second with VSync, 1920x1080, over 15 seconds, share of one core:

| Classic | Steam Deck preset | Ultra |
|---|---|---|
| 2.3 % | 6.3 % | 11.5 % |

From start to the first step of level 101 it took 4 to 5 seconds, including the loading picture, which waits for a key.

## Enlarging

Times and sizes are in [docs/background-upscaling.md](docs/background-upscaling.md#speed) and [docs/enhancement-cache.md](docs/enhancement-cache.md#the-whole-game). In short: 63 to 74 seconds for all
22,680 images with 16 threads, 1.4 to 4 GB on disk.

## Not measured yet

| | State |
|---|---|
| Idle machine | UNVERIFIED |
| Presets at 60 to 240 Hz with VSync | UNVERIFIED |
| Processor use while a menu waits | UNVERIFIED |
| Memory after an hour of play, use of graphics memory | UNVERIFIED |
| Delay from key to picture | UNVERIFIED; worked out in [docs/input-analysis.md](docs/input-analysis.md#delay) |
| AMD, Intel, Steam Deck | BLOCKED, no device here |

Targets: [docs/performance-budgets.md](docs/performance-budgets.md).
