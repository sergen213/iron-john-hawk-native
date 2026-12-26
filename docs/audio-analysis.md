# Sound and music

## The original

It uses the Miles Sound System 3.6 (`mss32.dll`) through 41 functions.

| | |
|---|---|
| Sounds | 297 WAV files: 290 with 22,050 Hz, 8 bits, mono; 7 with 44,100 Hz |
| At the same time | 16. If all are in use, a new sound is not played and a message is logged (`0x426dfc`) |
| Music | nine tracks of the CD, 2 to 10 (redbook functions). When a track ends it starts again (`0x417c88`) |
| Speech | in the films; the engine can also play raw 22,050 Hz speech, but no script does |
| Films | 22,050 Hz, 16 bits, mono; one with 44,100 Hz |
| Volumes | digital sound 0 to 10, CD 0 to 10; scaled to the 0 to 127 of Miles |

- **No stereo position.** Only loudness depends on the place: *2500 / distance*, at most 100 of 127, for the sounds of animations (`0x410e58`). The distance is measured from the middle of the
  view, not from the hero. For sounds that scripts place (`SETSOUNDPOS`) loudness also depends on the distance to the middle of the view.
- Sounds of animations belong to frames, so steps and shots are as exact as the picture.
- The program does not use Miles' timer for sound, only as its clock ([timing-analysis.md](timing-analysis.md)).

## Our version

| Part | File |
|---|---|
| What the game asks for: voices, volumes, tracks | `src/port/media_sound.cpp`, `src/port/media_music.cpp` |
| Voices and music on our side | `src/host/sound.cpp`, `src/host/music.cpp` |
| Mixer: 48,000 Hz, stereo, 4-point interpolation, changes of volume without clicks | `src/audio/mixer.cpp` |
| Output | SDL 3 |

- Music comes from `music/track02.wav` to `track10.wav` in the imported game, mapped into memory. A missing track is silent.
- Groups with a volume of their own: music, effects, speech (sound of the films), and all together.
- If the chosen device disappears, sound goes on through the default one. Without any device the game runs silently at normal speed.
- For the wide picture, loudness is still worked out from the middle of the original view ([widescreen.md](widescreen.md)).

## Differences

| | |
|---|---|
| Resampling | Miles mixed at the rate of the driver; ours is smoother. Classic does this too, because the original method is not known |
| Start of a track | at once; a CD drive needed time to find it |

## Checked

| Check | Result |
|---|---|
| All 9 tracks are found after an import from the CUE | PASS |
| Game without a sound device (SDL's dummy driver) | PASS |
| Listening to music, sounds and films next to the original | UNVERIFIED |
| Change of the device while playing | UNVERIFIED |
