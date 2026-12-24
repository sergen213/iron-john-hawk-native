# Performance

**Preliminary.** The machine was busy with other work (load about 90 on 16 threads), so the numbers are a lower limit and vary. Measurements on an idle machine are still missing.

## How to measure

```sh
ijh-native --benchmark 30 --preset ultra --borderless --renderer vulkan
```

It starts in level 101, draws as fast as possible without waiting for the monitor, and prints averages, the slowest pictures, processor time and memory. Write down computer, driver, size of
the window, version, and the load of the machine.

## Window pictures per second

Ryzen 7 5700X3D, GTX 1080 Ti (driver 580), CachyOS, invisible desktop, preset Ultra, 8 seconds, 2026-12-23.

| Window | Vulkan | OpenGL | Budget for 240 a second |
|---|---|---|---|
| 1920x1080 | 1189 | 686 | reached on average |
| 3840x2160 | 726 | 374 | reached on average |

Details of the run in 1920x1080 with Vulkan:

| | |
|---|---|
| Time of a picture: median, 95 %, 99 % | 0.39 ms, 3.13 ms, 5.62 ms |
| Slowest 1 %, slowest 0.1 % | 122 and 67 pictures a second |
| Steps of the game | 14.4 a second |
| Memory of the process | 159 MiB, before enlarged pictures |

The slowest pictures miss the 4.17 ms of 240 Hz. Whether that comes from the load of the machine is UNVERIFIED.

## Enlarging

Times and sizes are in [docs/background-upscaling.md](docs/background-upscaling.md#speed) and [docs/enhancement-cache.md](docs/enhancement-cache.md#the-whole-game). In short: 63 to 74 seconds for all
22,680 images with 16 threads, 1.4 to 4 GB on disk.

## Not measured yet

| | State |
|---|---|
| Idle machine; each preset | UNVERIFIED |
| Presets at 60 to 240 Hz with VSync | UNVERIFIED |
| Memory after an hour of play, use of graphics memory | UNVERIFIED |
| Processor use in Classic, and while a menu waits | UNVERIFIED |
| Loading time of a level | UNVERIFIED |
| Delay from key to picture | UNVERIFIED; worked out in [docs/input-analysis.md](docs/input-analysis.md#delay) |
| AMD, Intel, Steam Deck | BLOCKED, no device here |

Targets: [docs/performance-budgets.md](docs/performance-budgets.md).
