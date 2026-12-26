# Testing

There are two main kinds of checks: automated tests, and the comparison of our functions with the original program in `ijh-reference`. The table has these and
some smaller ones. Only the tests without the game run in public CI, because the others need your own copy.

| Check | Needs | Command |
|---|---|---|
| Automated tests | nothing; more of them run with the game folder | `scripts/build.sh`, or `ctest --preset linux-release` |
| Test scripts | game folder | `ijh-native --headless --script FILE --output DIR` |
| Comparison with the original | game folder with `IJWIN.EXE`, `ijh-reference` | `IJH_PORT=compare ijh-reference ...`, `--replay` with `--state-log` |
| The original under Wine | game folder with `IJWIN.EXE`, Wine | `scripts/reference/run.sh compare SCENARIO...` |
| Real mouse in the main menu | game folder, KWin | `scripts/headless.sh --size 2560x1440 -- scripts/tests/real-input.sh BUILD_DIR GAME_DIR 2560 1440` |
| Self-test of a computer | nothing | `ijh-native --self-test` |

No check may open a window on your desktop or play sound. Results are PASS, FAIL, SKIPPED, BLOCKED or UNVERIFIED; exit status 77 means skipped.

## Automated tests

CTest runs one GoogleTest program per folder of `tests/`, and scripts for the running program. `tests/reference` covers what only `ijh-reference` has, the
calls into 32-bit code and the Windows functions, and is built only with `IJH_BUILD_REFERENCE=ON`. Labels say what a test needs:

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

`scene LEVEL` compares every picture that the enhanced view is made from with the game's own pixels. Shadows and added light are left out,
because the original's routines, and so ours, overrun their edges.

### Sanitizers

```sh
scripts/build.sh --preset linux-asan        # also linux-ubsan
```

What was found with the original program in the process, up to version 0.1.2. It has not been repeated with the port:

- The unit tests pass with both, also those that run 32-bit code.
- AddressSanitizer: a level runs. The game's own memory is one fixed area that is not checked. The memory limit of `restarts` and `soak` does not
  hold, because freed blocks are kept for a while.
- UndefinedBehaviorSanitizer: add `-fno-sanitize=alignment` to the compiler flags, because the program passes pointers with any alignment.
  A plain `linux-ubsan` build ended in the first level.
- ThreadSanitizer crashes when the first 32-bit code runs, which only `ijh-reference` still has. It works for the modules without such code, for
  example `ijh_audio_tests`.

### Known limits

- The simulation is compared with the original only for recorded input; nobody has played the whole game through.
- Sound and music are not checked by ear.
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

The original program can record its input and replay it. The port has the same recorder. `--record` and `--replay` use it, and the files work in
`ijh-native`, in `ijh-reference` and in the original:

```sh
ijh-native ... --level 101 --record MINE.REC
ijh-native ... --replay MINE.REC                 # the recording holds the level
scripts/reference/recording.py --dump MINE.REC   # shows what was recorded
```

## Comparison with the original

`ijh-reference` maps the `IJWIN.EXE` of your copy and runs it inside our process. It has the options of `ijh-native`, is built only with
`IJH_BUILD_REFERENCE=ON` ([building.md](building.md#the-program-for-comparisons)) and is never shipped. `IJH_PORT` chooses what runs:

| `IJH_PORT` | What runs |
|---|---|
| `original` | the original alone |
| `native` (default) | our functions in the place of the original's |
| `compare` | both from the same state; everything the game can write is compared afterwards |

**Function by function.** After the end `compare` prints a line for each function: calls, comparisons, differences. A function without a comparison is not
proven, so look at that number too. `IJH_PORT_ONLY=areas,camera` limits the run to some groups of functions.

```sh
export SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy
IJH_PORT=compare build/linux-release/src/reference/ijh-reference --headless --game-dir DIR --level 302 --script FILE
```

**Step by step.** `--state-log` writes one line per game step about all objects. The same recording must give equal files:

```sh
IJH_PORT=original build/linux-release/src/reference/ijh-reference --headless --game-dir DIR --level 302 --replay MINE.REC --state-log original.txt
build/linux-release/src/app/ijh-native --headless --game-dir DIR --level 302 --replay MINE.REC --state-log ours.txt
cmp original.txt ours.txt
```

Results of 2026-12-26: with recorded input in all 22 levels the state was equal after every step that both logs hold. Our functions inside
`ijh-reference` were compared for up to 5742 steps in a level, `ijh-native` itself for up to 1276. The shortest recordings end after 26 and 32 steps, in 402
and 701, where the hero dies. The recordings do not play the levels through.

### The original under Wine

`scripts/reference/run.sh` replays the same recording in the original program under Wine and in our program, and stops both at the same steps. It finds the
steps by a breakpoint in the original's code, so our side has to be `ijh-reference`, no longer `ijh-native`. This has not been run since the change.
`scripts/compare-shots.py` then compares pictures, the state of the game at every step, and saved games. [reference-baseline.md](reference-baseline.md)
has the results and explains the method.

```sh
scripts/reference/run.sh compare walk               # one scenario, both programs, then the comparison
scripts/reference/run.sh ours level-302             # only our side, after a change; the reference stays valid
scripts/compare-shots.py .local/Reference/captures/*
```

`IJH_NATIVE=PATH` selects our program. The default is still `build/Reference/src/app/ijh-native`, so set it to `ijh-reference`, together with `IJH_PORT`.

To add a scenario, write a text file in `scripts/reference/scenarios/`. `scripts/reference/recording.py` explains its commands. Inside levels one
`idle 1` is one game step (five clock ticks, 69 ms); in menus it is one picture. Pictures and traces stay in `.local/Reference/`, which Git ignores.
