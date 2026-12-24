# State of the native port

The goal is the whole game as our own C++ source, without the original program ([decision 0](architecture-decisions.md)).
**It is not reached: the original `IJWIN.EXE` still runs.** Rewritten functions take the place of original ones inside it.

<!-- counts: scripts/port-status.py -->
| | Functions | Bytes of original code | Share |
|---|---|---|---|
| In scope: the game itself | 494 and more | 199659 | 100.0 % |
| Rewritten | 141 | 99576 | 49.9 % |
| Proven equal | 140 | 99556 | 49.9 % |
| Not needed any more: helpers of these | 19 | 2534 | 1.3 % |
| Still original | 334 | 76662 | 38.4 % |
| Between them: functions reached only through pointers, and tables | not counted yet | 20887 | 10.5 % |

The 309 functions of the C runtime are not rewritten; our own libraries take their place.

| Address | Function | Source | Comparisons | Different |
|---|---|---|---|---|
| `0x401b64` | draw the map in front of an object | `src/port/drawing.cpp` | 178251 | 0 |
| `0x403f80` | unmark pictures | `src/port/resources_pictures.cpp` | 8815 | 0 |
| `0x403fe0` | start the picture cache | `src/port/resources_pictures.cpp` | 3 | 0 |
| `0x4040c8` | end the picture cache | `src/port/resources_pictures.cpp` | 0 | 0 |
| `0x4040dc` | add a picture file | `src/port/resources_pictures.cpp` | 71 | 0 |
| `0x404110` | add a picture by its name | `src/port/resources_pictures.cpp` | 71 | 0 |
| `0x404154` | add a picture | `src/port/resources_pictures.cpp` | 71 | 0 |
| `0x404378` | remove a picture | `src/port/resources_pictures.cpp` | 32 | 0 |
| `0x404450` | free pictures | `src/port/resources_pictures.cpp` | 51 | 0 |
| `0x4044f0` | get a picture | `src/port/resources_pictures.cpp` | 92925 | 0 |
| `0x4046e4` | release a picture | `src/port/resources_pictures.cpp` | 92443 | 0 |
| `0x404f5c` | use a list of keywords | `src/port/resources_level.cpp` | 470 | 0 |
| `0x404f88` | next keyword | `src/port/resources_level.cpp` | 2891 | 0 |
| `0x4051a0` | read a number | `src/port/resources_level.cpp` | 3680 | 0 |
| `0x405254` | read a number if there is one | `src/port/resources_level.cpp` | 170 | 0 |
| `0x405400` | read a truth value | `src/port/resources_level.cpp` | 21 | 0 |
| `0x4054b4` | read a text | `src/port/resources_level.cpp` | 373 | 0 |
| `0x405990` | start copies of archives | `src/port/resources_disc.cpp` | 6 | 0 |
| `0x405a84` | end copies of archives | `src/port/resources_disc.cpp` | 3 | 0 |
| `0x405b48` | current drive | `src/port/resources_disc.cpp` | 135 | 0 |
| `0x405be4` | size of a file | `src/port/resources_disc.cpp` | 174 | 0 |
| `0x405c20` | can a file be read | `src/port/resources_disc.cpp` | 78 | 0 |
| `0x405c4c` | free space of a drive | `src/port/resources_disc.cpp` | 99 | 0 |
| `0x405dec` | copy an archive | `src/port/resources_disc.cpp` | 18 | 0 |
| `0x405eb0` | from the last character | `src/port/resources_disc.cpp` | 81 | 0 |
| `0x405ef8` | make a list of copies | `src/port/resources_disc.cpp` | 6 | 0 |
| `0x405f2c` | read the list of copies | `src/port/resources_disc.cpp` | 6 | 0 |
| `0x406008` | write the list of copies | `src/port/resources_disc.cpp` | 93 | 0 |
| `0x406070` | size of all copies | `src/port/resources_disc.cpp` | 111 | 0 |
| `0x4060b8` | drop a copy from the list | `src/port/resources_disc.cpp` | 18 | 0 |
| `0x40612c` | make room for an archive | `src/port/resources_disc.cpp` | 36 | 0 |
| `0x406220` | add a copy to the list | `src/port/resources_disc.cpp` | 18 | 0 |
| `0x4063b4` | use the copy of an archive | `src/port/resources_disc.cpp` | 908 | 0 |
| `0x4065bc` | use the copy of a level | `src/port/resources_disc.cpp` | 78 | 0 |
| `0x4078ec` | forget all archives | `src/port/resources_archive.cpp` | 3 | 0 |
| `0x407918` | report open archives | `src/port/resources_archive.cpp` | 3 | 0 |
| `0x40795c` | close all archives | `src/port/resources_archive.cpp` | 3 | 0 |
| `0x4079e4` | open an archive | `src/port/resources_archive.cpp` | 1438 | 0 |
| `0x407c1c` | close an archive | `src/port/resources_archive.cpp` | 1441 | 0 |
| `0x407c5c` | read an archive's header | `src/port/resources_archive.cpp` | 1468 | 0 |
| `0x407dd0` | read an archive's index | `src/port/resources_archive.cpp` | 15 | 0 |
| `0x407eb4` | index of an archive | `src/port/resources_archive.cpp` | 1138 | 0 |
| `0x407fdc` | find in an archive | `src/port/resources_archive.cpp` | 1450 | 0 |
| `0x408474` | record in an archive | `src/port/resources_archive.cpp` | 9 | 0 |
| `0x4084b8` | read a file of an archive | `src/port/resources_archive.cpp` | 701 | 0 |
| `0x40b804` | allocate quietly | `src/port/resources_memory.cpp` | 6494 | 0 |
| `0x40b898` | allocate | `src/port/resources_memory.cpp` | 4758 | 0 |
| `0x40b8f8` | free | `src/port/resources_memory.cpp` | 5756 | 0 |
| `0x40ca80` | free a type of objects | `src/port/resources_animations.cpp` | 180 | 0 |
| `0x40dbf8` | object touches an area | `src/port/search.cpp` | 13375 | 0 |
| `0x40dea4` | area in front of a point | `src/port/drawing.cpp` | 22199 | 0 |
| `0x40e004` | draw what stands in front of an image | `src/port/drawing.cpp` | 71974 | 0 |
| `0x40e188` | point within an object | `src/port/search.cpp` | 30505 | 0 |
| `0x40e20c` | point inside an area | `src/port/collision.cpp` | 68705 | 0 |
| `0x40e37c` | object at a point | `src/port/search.cpp` | 15000 | 0 |
| `0x40e3e4` | target straight ahead | `src/port/search.cpp` | 15401 | 0 |
| `0x40e77c` | target in a cone | `src/port/search.cpp` | 15389 | 0 |
| `0x40ee88` | line of sight | `src/port/search.cpp` | 21131 | 0 |
| `0x40f1a8` | walk straight on | `src/port/search.cpp` | 22396 | 0 |
| `0x40fa94` | light palette | `src/port/light.cpp` | 21934 | 0 |
| `0x40fe78` | object on the screen | `src/port/drawing.cpp` | 22923 | 0 |
| `0x410130` | draw all objects | `src/port/drawing.cpp` | 406 | 0 |
| `0x410e20` | objects draw the display | `src/port/script_step.cpp` | 406 | 0 |
| `0x410e58` | step of the game | `src/port/script_step.cpp` | 406 | 0 |
| `0x411264` | show an animation | `src/port/script.cpp` | 6002 | 0 |
| `0x4116d8` | destroy an object | `src/port/script_step.cpp` | 11 | 0 |
| `0x411704` | load an animation | `src/port/resources_animations.cpp` | 477 | 0 |
| `0x41261c` | new area | `src/port/areas.cpp` | 3022 | 0 |
| `0x412880` | copy an area | `src/port/areas.cpp` | 1800 | 0 |
| `0x41294c` | new copy of an area | `src/port/areas.cpp` | 900 | 0 |
| `0x412990` | remove an area | `src/port/areas.cpp` | 910 | 0 |
| `0x412a2c` | move an area | `src/port/script_places.cpp` | 436 | 0 |
| `0x412a94` | turn an area | `src/port/areas.cpp` | 6000 | 0 |
| `0x412d24` | new lamp | `src/port/areas.cpp` | 935 | 0 |
| `0x412d80` | new light area | `src/port/areas.cpp` | 3000 | 0 |
| `0x413478` | read a type of objects | `src/port/resources_types.cpp` | 68 | 0 |
| `0x4147cc` | skip a type of objects | `src/port/resources_types.cpp` | 3 | 0 |
| `0x41554c` | contact with an area | `src/port/collision.cpp` | 87909 | 0 |
| `0x4163d8` | meet an area | `src/port/physics.cpp` | 6213 | 0 |
| `0x4164c0` | contact of two objects | `src/port/collision.cpp` | 25411 | 0 |
| `0x416ab0` | meet an object | `src/port/physics.cpp` | 1483 | 0 |
| `0x416cc4` | look for the next contact | `src/port/physics.cpp` | 6251 | 0 |
| `0x417014` | step of all objects | `src/port/physics.cpp` | 3406 | 0 |
| `0x4180cc` | nothing read yet | `src/port/resources_open.cpp` | 3 | 0 |
| `0x4180e0` | bytes read so far | `src/port/resources_open.cpp` | 382 | 0 |
| `0x418248` | start of the folders | `src/port/resources_open.cpp` | 3 | 0 |
| `0x41833c` | is a file in an archive | `src/port/resources_open.cpp` | 1148 | 0 |
| `0x41841c` | find a file | `src/port/resources_open.cpp` | 968 | 0 |
| `0x418750` | open a file | `src/port/resources_open.cpp` | 908 | 0 |
| `0x418b8c` | close a file | `src/port/resources_open.cpp` | 899 | 0 |
| `0x418c00` | seek | `src/port/resources_open.cpp` | 6210 | 0 |
| `0x418c58` | tell | `src/port/resources_open.cpp` | 496 | 0 |
| `0x418c78` | read | `src/port/resources_open.cpp` | 11125 | 0 |
| `0x418d08` | write | `src/port/resources_open.cpp` | 57 | 0 |
| `0x418d24` | get a character | `src/port/resources_open.cpp` | 3687 | 0 |
| `0x418e48` | end of a file | `src/port/resources_open.cpp` | 387 | 0 |
| `0x418ed4` | put a character back | `src/port/resources_open.cpp` | 177 | 0 |
| `0x4192d0` | keep between | `src/port/script.cpp` | 18374 | 0 |
| `0x41b5cc` | find a path | `src/port/search.cpp` | 9079 | 0 |
| `0x41be1c` | value of a variable | `src/port/script.cpp` | 21595 | 0 |
| `0x41c850` | change a variable | `src/port/script.cpp` | 21150 | 0 |
| `0x41cb44` | point in a direction | `src/port/script_objects.cpp` | 282 | 0 |
| `0x41cbf4` | create an object | `src/port/script_objects.cpp` | 238 | 0 |
| `0x41cc8c` | create an area | `src/port/script_places.cpp` | 553 | 0 |
| `0x41ce20` | draw lightning | `src/port/script_media.cpp` | 258 | 0 |
| `0x41d81c` | tell the objects around | `src/port/script_objects.cpp` | 511 | 0 |
| `0x41d974` | create a light | `src/port/script_places.cpp` | 317 | 0 |
| `0x41da50` | create a light area | `src/port/script_places.cpp` | 208 | 0 |
| `0x41db64` | look for a path | `src/port/script_objects.cpp` | 691 | 0 |
| `0x41dc80` | fill in a text | `src/port/script.cpp` | 2935 | 0 |
| `0x41de68` | angle | `src/port/script.cpp` | 18327 | 0 |
| `0x41df68` | direction | `src/port/script.cpp` | 18567 | 0 |
| `0x41e354` | run a procedure | `src/port/script.cpp` | 48733 | 0 |
| `0x426488` | run its own procedure | `src/port/script.cpp` | 12883 | 0 |
| `0x4264bc` | tell an object | `src/port/script.cpp` | 131683 | 0 |
| `0x426510` | update an object | `src/port/script_step.cpp` | 6307 | 0 |
| `0x42a348` | follow an object | `src/port/script_places.cpp` | 219 | 0 |
| `0x42a354` | follow an object too | `src/port/script_places.cpp` | 203 | 0 |
| `0x42a37c` | stop following an object | `src/port/script_places.cpp` | 15220 | 0 |
| `0x42a910` | camera | `src/port/camera.cpp` | 15409 | 0 |
| `0x42b590` | draw the map | `src/port/drawing.cpp` | 408 | 0 |
| `0x42b71c` | keep the next level | `src/port/script_media.cpp` | 258 | 0 |
| `0x42ef50` | to the screen's colours | `src/port/resources_pictures.cpp` | 432 | 0 |
| `0x42efbc` | unpack a row | `src/port/resources_pictures.cpp` | 825 | 0 |
| `0x42f10c` | load a TGA | `src/port/resources_pictures.cpp` | 450 | 0 |
| `0x42f3f8` | load an RLE | `src/port/resources_pictures.cpp` | 6028 | 0 |
| `0x42f454` | load a sprite | `src/port/resources_pictures.cpp` | 5961 | 0 |
| `0x42f4b0` | load an old sprite | `src/port/resources_pictures.cpp` | 324 | 0 |
| `0x42f52c` | kind of a picture | `src/port/resources_pictures.cpp` | 326 | 0 |
| `0x42f5b0` | load a picture file | `src/port/resources_pictures.cpp` | 104 | 0 |
| `0x42f5f0` | load a picture by its name | `src/port/resources_pictures.cpp` | 104 | 0 |
| `0x42f628` | load a picture | `src/port/resources_pictures.cpp` | 6136 | 0 |
| `0x42f648` | load a palette | `src/port/resources_pictures.cpp` | 180 | 0 |
| `0x42f6ac` | make a surface | `src/port/resources_pictures.cpp` | 180 | 0 |
| `0x42f748` | copy a surface | `src/port/resources_pictures.cpp` | 180 | 0 |
| `0x42fcf8` | set a pixel | `src/port/resources_pictures.cpp` | 133901 | 0 |
| `0x4304a8` | put a piece into the picture | `src/port/drawing.cpp` | shown by `0x4315e4` | - |
| `0x430910` | draw an image as it is | `src/port/drawing.cpp` | 1604 | 0 |
| `0x430960` | draw an image | `src/port/drawing.cpp` | 73578 | 0 |
| `0x4315e4` | paint the picture | `src/port/drawing.cpp` | 586 | 0 |
| `0x431744` | empty the picture | `src/port/drawing.cpp` | shown by `0x4315e4` | - |
<!-- end of counts -->

## How a function is proven

`IJH_PORT=compare` runs both versions of a function from the same state and then compares everything the program can write, about 860 KB,
and the result. At the first call it also tries up to 5000 varied situations, so that branches are compared which play rarely reaches. A
difference, or a run without any comparison, makes the program end with an error. While the original runs for a comparison, everything it calls is
original too; rewritten parts of it are compared by themselves on the way. `IJH_PORT=original` switches all rewritten functions off.

Not compared: memory that other threads of the program write at any time and scratch memory of the C library (listed in `src/port/port.cpp`), and
the stack. Some functions have a comparison of their own (`prove` in `src/port/port.h`):
- Drawing keeps its lines in our own structures. The pieces of every image and all finished pixels are compared, also for invented images and piles.
- Functions that use the heap or files write a journal, and both versions get the same blocks (`resources_journal.h`).
- Script operations run as a rehearsal first, in which calls to the outside are only noted and answered (`script_rehearsal.h`).

Functions that play never calls are called by the comparison itself with invented situations. A few results of the original depend on memory it
never sets; the comparison accepts and counts them only if they are possible results of the same search.

Besides that, a recording of input is played twice in each level, with original and with native functions, and the state of all objects is compared
after every step: 22 of 22 levels equal, 26 to 1708 steps each, 10595 in total. The short ones end early because the hero dies. This run had all
functions below except those of `resources*.cpp`; with these, levels 101, 302 and 803 were played with every picture exact.

## What we know about the original's arithmetic

- It calculates with 53-bit precision, so `double` gives the same results as its x87 code.
- It turns numbers into whole ones by cutting off the fraction.

## Mistakes of the original that we keep

They can be seen or change the game, so the rewrite has them too, each with a comment at its place.

- Light that is added leaves out the first pixels of a piece, reaches one pixel beyond it, and blue alone does not stay full when it overflows.
- A shadow exchanges its first four pixels in pairs.
- A filled piece under a transparent one gets the length and the color of the upper one.
- Whether an object is on the screen is decided with the wrong sign for two heights of its shadow.
- The search for a path does not look a second time at the point it took last from its list.

## Order of work

1. Camera, light, physics, collisions. **Done.**
2. Drawing of a level. **Done.**
3. Resources: archives, pictures, animations, types of objects. **Done** but for 0x41343c and 0x40ca40, which the comparison cannot hook.
4. Script interpreter with its 196 operations, sight, targets, paths, areas. **Done.**
5. Loading a level, saved games.
6. Dialogs, display, films, sound and input.
7. Data into structures of our own, then a start without the original program.
