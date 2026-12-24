# Films

39 Smacker files (`SMK2`), 339 seconds together.

| | Files |
|---|---|
| 600x300, 15 pictures a second, sound 22,050 Hz 16 bits mono | 35 |
| 640x400, the same | 2 |
| 600x300, 23.8 pictures a second | 1 |
| 600x300, 15 pictures a second, sound 44,100 Hz | 1 |

They have 256 colours, which can change from picture to picture.

## The original (`0x427bc4`)

It uses nine functions of `smackw32.dll`. Each picture is decoded into a buffer that looks like one of the game's own run-coded sprites and is then drawn in the middle of a black screen. Space, Enter or Escape ends a
film; a key that was down when it began has to be released first. Scripts start films with `PLAYMOVIE`, or with `PLAYRATEDMOVIE`, which takes one of two versions depending on a
setting (supposed: violence). Films are left out when the sound system could not be opened; ours always reports success.

## Our version

`src/win32/smack.cpp` offers the nine functions; `src/video/smacker.cpp` decodes with FFmpeg (`smackvid`, `smackaud`). The game still draws the picture itself.

- Pictures are due at multiples of the exact picture time since the beginning. The sound begins with the first picture and runs on the sound device. Nothing corrects a drift between
  the two; the longest film has 66 seconds.
- In a wide window films keep their size and proportions.
- `gameplay.skip_intro` reports `INTRO.SMK` as missing, which the program allows for.
- Enhanced enlarges the whole picture in the background, like that of a menu, one at a time. The last enlarged picture stays until the next one is ready, so on a slow processor
  pictures of a film can be left out (reading of `src/app/display.cpp`, not measured).

## Missing on the disc

Nine films that scripts name do not exist on it; the program logs this and goes on. List: [level-compatibility.md](level-compatibility.md#files).

## Checked

| Check | Result |
|---|---|
| Unit tests with synthetic films | `tests/video` |
| Skipping the intro with a controller | PASS (`tests/input/controller_only.sh`) |
| Watching all films to the end | UNVERIFIED |
