# Collision and movement

This describes the original. It was read in `IJWIN.EXE`; addresses and numbers are those of the program. Our own version in `src/port/collision.cpp`,
`areas.cpp` and `physics.cpp` keeps all of it and is compared with the original ([port-status.md](port-status.md)). The inspector shows the areas and bodies ([level-inspector.md](level-inspector.md)).

## Space

- x to the right, y down the screen on the floor, z upwards, all in pixels of the map. Shown at (x, y - z).
- An object is an upright cylinder: radius and height (hero: 20 and 90). With radius or height 0 it neither collides nor moves by its speed;
  only scripts can place it.
- An area is an upright prism: a polygon with 3 to 30 corners, a lower and an upper height. There are no slopes; stairs are many flat areas.
- Positions and speeds are 64-bit floating point numbers, corners and heights whole numbers.

## Point in polygon (`0x40e20c`)

First the bounds, with their edges outside. Then the number of sides that lie above the point; odd means inside. The slopes of the sides are stored in
the file. The point is rounded to whole pixels before.

## One step (`0x417014`)

For all objects at once:

1. **Gravity.** An object that does not stand exactly on its area, or has a vertical speed, gets 2 pixels per step faster downwards (`GRAVITY`; 2 in
   all levels).
2. **Movement** of this step = speed + movement of the animation frame. Below z = 0 nothing moves.
3. **First contact.** For each object the program looks for the earliest contact in this step, with other objects (`0x4164c0`) and with areas (`0x41554c`).
4. The earliest contact of all counts. All objects move up to that moment, the two that touch are answered, new contacts are looked for.
   This repeats until the step is over.
5. Objects within one pixel of the upper side of their area are put onto it, and their vertical speed becomes 0.

So fast objects do not pass through walls: the way is tested, not only its end.

### Answers

| Contact | Result |
|---|---|
| Side of an area | The part of the movement along the side stays: figures slide along walls |
| Corner of an area | The same with the direction from the corner to the object |
| Area not more than 25 pixels higher (`STEPUP`) | No obstacle; the object is lifted onto it |
| From above | It lands; the horizontal movement stays |
| From below | The upward movement ends |
| Two objects | Each keeps the part of its movement across the line between them |
| Third contact of an object in one step | Horizontal movement ends |
| Fourth | No further contact is looked for in this step |

After a contact an object is kept 0.01 of a step away. Scripts read what was touched in `AreaOn`, `AreaHit`, `ObjOn` and `ObjHit`.

## Triggers and sight

- Areas marked as triggers do not take part above. Scripts ask for them: point in area, object in area, first and next area.
- Lines of sight (`0x40ee88`) and paths along way points (`0x40f1a8`) use the same areas.
- Distances for scripts and sounds are not exact roots: larger difference + half of the smaller one (`0x40e104`).

## Limits of the original

| Limit | Value |
|---|---|
| Objects | 256 |
| Solid and trigger areas in a level | 200 |
| Corners of an area | 30 |

## Checked

Position, speed and state of the hero are compared with the original step by step: under Wine up to version 0.1.2
([reference-baseline.md](reference-baseline.md)), and since the rewrite with `ijh-reference` ([testing.md](testing.md#comparison-with-the-original)).
