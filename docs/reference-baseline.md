# Reference baseline

How `ijh-native` compares with the original program of the disc, `IJWIN.EXE` (SHA-256 `6dd5cd80…506f`), running under Wine 11.23. Measured on
2026-12-23. This page has the method, the state of the game and the timing; [visual-reference.md](visual-reference.md) has the pictures.

**These are results from before the rewrite.** At that time `ijh-native` ran the original's code. The native port is compared with that code inside
`ijh-reference` instead: [testing.md](testing.md#comparison-with-the-original). The scripts on this page need the original's code on our side too, so select
`ijh-reference` with `IJH_NATIVE`; they have not been run again since.

**Result:** with the same input, both programs compute the same game. In 28 scenarios, among them the start of all 22 levels, the random generator,
the camera and every object are equal after each of 4508 game steps, and a saved game is equal byte for byte.

## Reproduce

```sh
scripts/reference/run.sh compare walk                  # both programs, then the comparison; the first run creates the Wine prefix
scripts/reference/run.sh wine walk                     # only the original
scripts/reference/run.sh ours walk                     # only ours; IJH_NATIVE=PATH selects the program
scripts/reference/run.sh ours --enhanced walk          # ours with the Enhanced profile, in its own folder
scripts/compare-shots.py .local/Reference/captures/*   # compares again what is there; exit status 1 when anything differs
```

Needed: `.local/game` with a complete game folder, Wine, `bwrap`, `kwin_wayland`, `Xwayland`, PipeWire, and Python with numpy, Pillow and
python-xlib. The original runs in its own prefix (`.local/reference-prefix`) in a sandbox without network, on an invisible screen of 640x400, and
its sound ends in a null sink. The program file is never changed.

## Method

**Same input.** The program has a recorder: `-W FILE` writes the input, `-R FILE` replays it. It counts keyboard polls, and a level polls exactly
once per step (inventory and dialogs: once per picture), so a recording puts each key on an exact step. `scripts/reference/recording.py` makes such
recordings from the text files in `scripts/reference/scenarios/`.

**Same moment.** `scripts/reference/ijhref.py` sets a hardware breakpoint on the poll (`0x40add4`) in either program. The game stops there after each
step. The driver then reads the state, and takes a picture where the scenario asks for one.

**What a replay depends on:**

| Possible influence | Effect |
|---|---|
| Speed of the computer, picture rate, 72 Hz clock (`0x50e8d4`) | None found. Wine ran at 8 to 14 steps per second on a busy computer, with equal results. A step only waits for the clock |
| Random numbers | The generator (`0x434f6f`) always starts with 1; the program never seeds it |
| Sound device | Needed. Without one the sound handles in the objects are 0. Pictures stayed equal, but the state did not |
| Sound that is still playing | Scripts can ask for it (`GetSoundStatus`), so a replay could depend on real time there. No scenario showed it |
| Mouse | Recorded like the keys. The scenarios keep it still |

**The file:** length of the level name (16 bit) and the name; version 7, shift state and 128 key states; then records of a mark (`8888` for keys, `eeee`
for the mouse), a number of polls and the input that holds for them. A header for the mouse follows the first key record. The position in the file
and the polls left (`0x468eec`) tell the driver which step the game is in.

## Results

"State" means the random generator, the camera, and every field of every object that a saved game holds.

| Scenario | Steps compared | Reference and ours | Result |
|---|---|---|---|
| `stand`: first level without input | 360 | equal | PASS |
| `walk`: walk, turn, roll, run, jump | 185 | equal | PASS |
| `shoot`: fire the pistol | 167 | equal | PASS |
| `death`: hurt by crabs, death, end of the level | 240 | equal; both end at step 239 | PASS |
| `load`: load a saved game of the disc from the menu, then play | 62 | equal | PASS |
| `save`: inventory, save under a name, walk, load it again | 448 | equal; `SAVE.SAV` has the same 182302 bytes | PASS |
| `level-101` to `level-803`: 22 levels, stand, walk, turn, fire, jump | 3046 | equal. 402 and 701 end at the same step with the death film | PASS |
| `film`, `menu`, `credits`, `loading` | no game state | see [visual-reference.md](visual-reference.md) | |
| Enhanced profile: `walk`, `death`, `shoot`, `save`, `level-302`, `level-502` | 1320 | equal | PASS |
| Key codes and mouse input that both programs record for the same input | 20 keys, 2 buttons, 2 movements | equal | PASS |
| Sound output, CD music | | only to a null sink, not compared | UNVERIFIED |
| Joystick | | not compared; the recorder does not cover it | UNVERIFIED |
| Playing whole levels, transitions between levels, end of the game | | not replayed, except the way from 602 to 601 | UNVERIFIED |

A replay does not use DirectInput. The key test covers that part: it records with `-W` while real input arrives, from the X server under Wine and from
a test script in our program.

## Timing

Movement was the same in both programs, step by step. Speeds per second follow from five ticks per step.

| What | Per step | Per clock tick | Per second |
|---|---|---|---|
| Step of a level | 1 | 1/5 | 14.4 |
| Walk, forward and backward | 7 pixels of the map | 1.4 | 100.8 |
| Run (Shift) | 14 pixels | 2.8 | 201.6 |
| Roll | 16 pixels, for 4 steps | 3.2 | |
| Turn | 9 degrees | 1.8 | 129.6 |
| Walking animation | next of 8 pictures every 2 steps | 1/10 | 7.2 pictures; one cycle takes 16 steps, 1.11 s |
| From the poll that sees a key to the first picture with movement | 2 steps | 10 ticks | 139 ms |

Rates and load. The computer was busy with other builds (load 40 to 120 on 16 threads), which slowed Wine down, so take its numbers as a lower limit.

| What | Reference under Wine | Ours |
|---|---|---|
| Steps per second (190 steps of `stand`) | 13.98 | 14.40 |
| Time per step, median of the scenarios | 71.1 ms | 69.4 ms |
| Time per menu picture, median | 17.7 ms | 14.3 ms |
| Time per line of the credits, median | 16.8 ms | 14.3 ms |
| Time per film picture, median | 68.6 ms | 66.7 ms |
| CPU use in a level, share of one core, median (range) | 26 % (10 to 47) | 4 % (2.5 to 6) |

Menus and credits have no clock of their own: they show one picture per screen refresh. Ours assumes 70 Hz, the usual rate of a 400-line mode on
hardware of that time. The virtual screen under Wine runs at about 60 Hz, so its credits move slower. No measurement on a real Windows 95 computer
exists, so the 70 Hz are UNVERIFIED.

CPU use is lower because ours sleeps where the original waits in a loop. The driver's stop at every step is part of all numbers.
