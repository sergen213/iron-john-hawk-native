# Rules of the game

The rules are scripts of the game (`JOHN.X`, `PROCS.X` and those of the levels), read with `ijh-resources script`. Our program runs them
unchanged and has no own version of any rule. One step is 69.4 ms ([timing-analysis.md](timing-analysis.md)). The numbers were read, not
measured in play.

## Hero

| | Value |
|---|---|
| Body | radius 20, height 90 |
| Health | 100 is the full bar. It is `L9` of object 0 |
| Directions | 16, steps of 22.5 degrees; figures have pictures for 8 |
| Turning | one direction per step with a key, up to 8 with the mouse |
| Walk forward / backward, run | 7 / 7 and 14 pixels per step |
| Roll sideways | 16 pixels per step; the body shrinks to between 50 and 98 of height |
| Jump | upward speed 14, six frames after the animation has begun; when running at once. Gravity takes 2 per step |
| Climbing | while falling after a jump he is put onto an edge within reach (15 pixels around him) |
| Falling | losing more than 25 of speed in one step costs that much health |
| Poison | costs 5 health every 9 steps |
| Health packs | one is used by itself when health is below 50 or a hit would kill, and one for each 50 points of a hard hit |
| Death | 18 steps later the level ends |

He may do nothing in the air except keep moving. Shoot, roll, hit and climb are animations; while one of them runs, others cannot begin.

## Weapons

| Weapon | Damage | Steps between shots | Around the target | Ammunition |
|---|---|---|---|---|
| Pistol | 10 | 4 | - | bullets |
| Revolver | 15 | 5 | - | bullets |
| Shot pistol | 30 | 8 | radius 40 | shells |
| Rocket gun | 50 | 9 | radius 60 | rockets |
| Dynamite, rock | when it explodes or hits | animation | explosion | dynamite; rocks do not run out |

- Guns hit at once; no bullet flies. The target is looked for up to 500 pixels ahead: first along the line, then in a cone of 15 degrees to both
  sides, which widens for targets nearer than 150 pixels. Within the cone the strongest "magnet" wins, then the nearest.
- **Enemies outside of the 640x400 view cannot be aimed at and cannot be hurt.** The scripts test this with the position and size of the view. The
  wide view leaves these values as they are ([widescreen.md](widescreen.md)).
- An empty gun is reloaded from the inventory, which takes 0 to 3 steps longer. Without ammunition the next weaker one is taken.

## Common enemies

Most enemies use the same procedures and differ in numbers and animations.

| State | Behaviour |
|---|---|
| Guard | Stands at home and looks in its first direction, or walks back there |
| Attack | Follows the hero along way points, wanders if there is no way, strikes when it is near and faces him |
| Flee | Back home when half of its health is gone, if its type does that |
| Dead | Falls, may leave something behind, fades out |

- A guard notices the hero up to 300 pixels in front of it, 60 pixels less for each 45 degrees he is away from there, so 60 pixels behind its back.
  Being on the screen does not matter, and no sight line is asked for here.
- It gives up when he is more than 600 pixels away from its home, or 500 from itself.
- It turns 45 degrees every third step.
- An enemy that finds no way home is put there when it and its home are 200 pixels outside of the view.
- The common generator creates enemies only where they are at least 100 pixels outside of the view, unless the level sets it otherwise.

Bosses and special creatures have scripts of their own.

## Inventory

8 slots and 4 for quick use. Pistols, clips, health packs, dynamite and items of the story. At most 12 packs of ammunition of a kind. Contents
are script variables `G140` to `G171` and are part of a saved game ([save-compatibility.md](save-compatibility.md)).

## Chance

Scripts draw random numbers (146 places): what enemies leave behind, pauses, sparks. The numbers of a run depend on how many were drawn before.
Whether a replay repeats them is part of [reference-baseline.md](reference-baseline.md).

## Not found on the disc

The scripts name nine films that do not exist on it, among them the one for the hero's death; the game goes on without them. List:
[level-compatibility.md](level-compatibility.md#files).
