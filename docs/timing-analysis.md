# Timing

## The original

The only clock is a Miles timer with 72 Hz (`0x4276cc`). Its callback (`0x427694`) counts ticks at `0x50e8d4`. A step of a level begins with a look
at the counter and ends when five more ticks have passed (`0x42b11c`).

| What | Rate | Source |
|---|---|---|
| Clock | 72 Hz | `0x4276cc` |
| Step of a level: picture, simulation, scripts, animation, camera | 72 / 5 = **14.4 a second**, 69.4 ms | end of `0x42b11c` |
| Keyboard, mouse, joystick | read once per step; key presses are collected in between | `0x4037a8`, `0x40a3a0` |
| Menus and credits | one picture per screen refresh, 70 Hz in 640x400 | `0x40940c`, `0x409e40` |
| Films | 15 pictures a second, one film 23.8 | headers of the 39 films |

- A step can take longer than five ticks on a slow computer. The game then runs slower; it never skips anything.
- Speeds, pauses and lifetimes are numbers per step. No game rule uses elapsed time. The stopwatch at `0x4277ac` serves only the displays of loading time
  and frame rate.
- Drawing more often in the original loop would therefore make everything faster. That is why our loop keeps its order and its pace.

## Our version

| | |
|---|---|
| Clock | A thread wakes at absolute times of `CLOCK_MONOTONIC`, every 1/72 s, and counts the game's ticks (`src/host/clock.cpp`) |
| Waiting for the end of a step | The two waiting loops sleep until the next tick (`src/game/timing.cpp`) |
| Menus | Showing a picture waits 1/70 s, as the monitor did (`wait_for_monitor` in `src/host/picture.cpp`) |
| Films | `film_waits` sleeps while the next picture is not due yet (`src/host/film.cpp`) |
| After a pause of the computer | More than 250 ms behind: the clock goes on from now, nothing is made up for |
| Window without focus | The game goes on. The picture rate falls to `display.background_fps` (30), keys are released |

## Presentation

The window is drawn at its own rate. In Classic a new picture appears 14.4 times a second. In Enhanced the positions between the last two steps are
worked out for every refresh of the monitor (`src/app/scene_view.cpp`):

- The time of a step is the tick at which it began. 10 ms later its picture is taken as finished.
- From then on the picture moves from the step before to this one, in the time that lay between them. **What you see is one step, 69 ms, behind
  the original.** Classic has no such delay.
- A gap above 250 ms is a pause, and a distance above 160 pixels is a jump. Neither is interpolated.
- The frames of an animation still change 14.4 times a second. More pictures per second make movement smoother; they do not add
  animation frames.

| Setting | Effect |
|---|---|
| `display.vsync` | the monitor sets the pace |
| `display.fps_limit` | pictures per second at most, 0 to 1000; 0: no limit |
| `display.background_fps` | the same without focus |

The program sleeps when nothing changes: in Classic it draws only new pictures.

## Checked

| Check | Result |
|---|---|
| Game pictures per second during the benchmark, at 1189 window pictures per second | 14.4 |
| Speed of the game against the original, step by step | see [reference-baseline.md](reference-baseline.md) |
| 30, 60, 75, 90, 120, 144, 165, 180 and 240 Hz monitors | UNVERIFIED on real monitors |
| Suspend and resume | UNVERIFIED on hardware |
