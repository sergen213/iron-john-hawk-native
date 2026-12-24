# Testing

Four kinds of checks. Only the first runs in public CI, because the others need your own copy of the game.

| Check | Needs | Command |
|---|---|---|
| Unit tests | nothing | `scripts/build.sh`, or `ctest --preset linux-release` |
| Test scripts | game folder | `ijh-native --headless --script FILE --output DIR` |
| Comparison with the original | game folder, Wine | `scripts/reference/run.sh compare SCENARIO...` |
| Self-test of a computer | nothing | `ijh-native --self-test` |

No check may open a window on your desktop or play sound. Results are PASS, FAIL, SKIPPED, BLOCKED or UNVERIFIED; exit status 77 means skipped.

## Unit tests

One GoogleTest program per folder of `tests/`, with synthetic data only. The renderer tests start through `scripts/headless.sh`. It opens an
invisible desktop (KWin with a virtual output) with its own D-Bus session and without a sound device, and they are skipped when that is not
possible. The same script runs any other program out of sight:

```sh
scripts/headless.sh --size 1920x1080 --shot-after 5:/tmp/window.png build/linux-release/src/app/ijh-native --game-dir DIR
```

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
