# Animation

The format is in [resource-formats.md](resource-formats.md#gav-animation-0x411704), enlarging in [sprite-enhancements.md](sprite-enhancements.md).

| | |
|---|---|
| Material | GAV files: rendered figures, 8 directions (some files 16), one picture per frame |
| Amount | 17,351 frames, 12,577 pictures, 10,850 shadows |
| Colours | up to 256 per file, 5 bits per channel, a pixel is visible or not |
| Rate | none in the files. One frame per step: 14.4 a second |

## What a frame does

Playing a frame is part of the simulation (`0x410e58`). It can

- move the object by whole pixels. This is added to its speed before the collision test, so a walking figure advances exactly as its feet do,
- play a sound (658 frames do),
- set radius and height of the body,
- name points such as the muzzle of a gun, which start a script event.

A frame that is left out or shown twice would change movement, sound and hits. For that reason we never touch the sequence.

## Order of frames

1. The program goes to the next frame of the animation after the script event.
2. If a script has set `DestAct` and the frame has a branch to that animation, the branch is taken. So a figure ends its step before it stops.
3. Otherwise the default branch is taken, for example from the last frame back to the first.
4. Scripts can hold an animation or set animation, direction and frame directly.

## High refresh rates

Enhanced moves figures between two steps; their frames stay as they are. The point where the object stands is interpolated, not the corner of its
picture, because pictures differ in size from frame to frame. An object that appears in a slot used before has a new serial number and does
not glide from the old place to the new one.

We do not create frames between frames. Figures turn and swing their arms by many pixels in 69 ms, and all known methods smear such movements
([modernization-feasibility.md](modernization-feasibility.md)).

## Exceptions

One file (`FISHMON\BHT.GAV`) and four shadows are damaged on the disc; see
[resource-formats.md](resource-formats.md#exceptions).
