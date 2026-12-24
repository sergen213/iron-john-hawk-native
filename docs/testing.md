# Testing

Four kinds of checks. Only the first runs in public CI, because the others need your own copy of the game.

| Check | Needs | Command |
|---|---|---|
| Automated tests | nothing; more of them run with the game folder | `scripts/build.sh`, or `ctest --preset linux-release` |
| Test scripts | game folder | `ijh-native --headless --script FILE --output DIR` |
| Comparison with the original | game folder, Wine | `scripts/reference/run.sh compare SCENARIO...` |
| Real mouse in the main menu | game folder, KWin | `scripts/headless.sh --size 2560x1440 -- scripts/tests/real-input.sh BUILD_DIR GAME_DIR 2560 1440` |
| Self-test of a computer | nothing | `ijh-native --self-test` |

No check may open a window on your desktop or play sound. Results are PASS, FAIL, SKIPPED, BLOCKED or UNVERIFIED; exit status 77 means skipped.

## Automated tests

CTest runs one GoogleTest program per folder of `tests/`, and scripts for the running program. Labels say what a test needs:

| Label | Needs | Without it |
|---|---|---|
| `unit` | nothing; all data is made by the test | |
| `game` | `IJH_GAME_DIR`, the folder of your own copy | skipped |
| `gpu` | a graphics device; runs through `scripts/headless.sh` | skipped |

```sh
ctest --preset linux-release -L unit
IJH_GAME_DIR=DIR ctest --preset linux-release --parallel 6      # everything
```

A busy computer must not change a result. So tests wait for an event with a limit of minutes, compare times only with a lower limit, and
count game steps instead of seconds.

`scripts/headless.sh` opens an invisible desktop (KWin with a virtual output) with its own D-Bus session and without a sound device. The same
script runs any other program out of sight:

```sh
scripts/headless.sh --size 1920x1080 --shot-after 5:/tmp/window.png build/linux-release/src/app/ijh-native --game-dir DIR
```

### The real game under bad conditions

`tests/app/game_test.sh IJH_NATIVE CASE` runs one case; the head of the script lists them all. It covers missing and damaged files, a full disk,
no sound device, no display, no free memory below 4 GiB, `kill -9`, repeated loading and long play. The last two compare memory, open files and
threads after many rounds with those after the first quarter. CTest plays for one minute. For the long run:

```sh
IJH_GAME_DIR=DIR tests/app/game_test.sh build/linux-release/src/app/ijh-native soak 1800
```

`scene LEVEL` compares every picture that the enhanced view is made from with the program's own pixels. Shadows and added light are left out,
because the original's routines overrun their edges.

### Sanitizers

```sh
scripts/build.sh --preset linux-asan        # also linux-ubsan
```

The unit tests pass with both, also those that run 32-bit code. What works with the real game, and what does not:

- AddressSanitizer: a level runs, but only native memory is checked. The program's own memory is one fixed area, and its machine code has no
  checks. The memory limit of `restarts` and `soak` does not hold, because freed blocks are kept for a while.
- UndefinedBehaviorSanitizer: add `-fno-sanitize=alignment` to the compiler flags, because the program passes pointers with any alignment.
  A plain `linux-ubsan` build ends in the first level.
- ThreadSanitizer crashes when the first 32-bit code runs. It works for the modules without such code, for example `ijh_audio_tests`.

### Known limits

- The simulation is compared with the original only for the scenarios in `scripts/reference/scenarios/`; no test plays through a level.
- Loss of the sound device is tested with an event that the test sends, not with real hardware.
- When many programs use the graphics card, the driver may refuse memory or stop. The renderer tests try again for two minutes and then fail.
  Run them alone: `ctest -L gpu -j1`, and the rest with `ctest -LE gpu`.
- The Turkish locale test is skipped where `tr_TR.UTF-8` is not installed.
## Test scripts

A test script sends input to the running game and saves the game's pictures; `src/app/script.h` lists the commands. Its times are milliseconds or
ticks of the 72 Hz clock, so the same script does not hit the same game step every time. Use it to look at something. Use a scenario when two runs
must be equal.

```sh
SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy ijh-native --headless --game-dir DIR --config-dir /tmp/c --data-dir /tmp/d \
    --level 101 --script FILE --output /tmp/shots
```

The original program can record its input and replay it. `--record` and `--replay` use that recorder, and the files work in both programs:

```sh
ijh-native ... --level 101 --record MINE.REC
ijh-native ... --replay MINE.REC                 # the recording holds the level
scripts/reference/recording.py --dump MINE.REC   # shows what was recorded
```

## Comparison with the original

`scripts/reference/run.sh` replays the same recording in the original program under Wine and in `ijh-native`, and stops both at the same steps.
`scripts/compare-shots.py` then compares pictures, the state of the game at every step, and saved games. [reference-baseline.md](reference-baseline.md)
has the results and explains the method.

```sh
scripts/reference/run.sh compare walk               # one scenario, both programs, then the comparison
scripts/reference/run.sh ours level-302             # only our side, after a change; the reference stays valid
scripts/compare-shots.py .local/Reference/captures/*
```

`IJH_NATIVE=PATH` selects the program to test. The default is `build/Reference/src/app/ijh-native`.

To add a scenario, write a text file in `scripts/reference/scenarios/`. `scripts/reference/recording.py` explains its commands. Inside levels one
`idle 1` is one game step (five clock ticks, 69 ms); in menus it is one picture. Pictures and traces stay in `.local/Reference/`, which Git ignores.
