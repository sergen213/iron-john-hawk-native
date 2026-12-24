# Resource formats

How the files of the game are built. All numbers are little-endian, `s16` is signed. The layouts were read from the loaders in `IJWIN.EXE` (addresses in
brackets) and checked against every file of one disc: 25 archives with 1483 entries, 6 saved games and 68 level states. The readers are in
`src/formats`, one header per format. `ijh-resources` shows, checks, exports and draws the files.

| File | Contents | Header |
|---|---|---|
| `*.GOB` | archive | `gob.h`, search order in `game_files.h` |
| `*.TGA` | tiles, screens, buttons | `picture.h` |
| `*.GAV` | animations with shadows | `sprite.h` |
| `*.RLE` | one sprite picture | `picture.h` |
| `*.YAF`, `PROG.FNT` | fonts | `font.h` |
| `LEVEL.TXT`, `LEVEL.Y` | level description, text and compiled | `level.h`, `tokens.h` |
| `*.ARM` | areas, masks, light areas, way points | `area.h` |
| `*.SCR`, `*.X` | scripts, text and compiled | `script.h` |
| `LEVEL.SIZ` | u32: bytes that a level loads, for the loading bar | - |
| `*.LVL`, `SAVE.SAV` | state of a level, saved game | `save.h` |
| `*.WAV`, `*.SMK` | sounds and music, Smacker movies | - |

## Names and search order

Paths look like `LEVELS\1BEACH\BEACH\BCH0_0.TGA`; case does not matter. The program (0x41841c) takes a loose file if there is one. Otherwise it replaces
a folder of the path by an archive of the same name, starting with the deepest folder: here `LEVELS\1BEACH\BEACH.GOB` with the entry `BCH0_0.TGA`,
then `LEVELS\1BEACH.GOB` with `BEACH\BCH0_0.TGA`, and so on.

Texts have a compiled twin that is preferred: `x.SCR` becomes `x.X`, `LEVEL.TXT` becomes `LEVEL.Y`. The settings `ReadXFiles` and `ReadBinaryText` in
`IronJohn.INI` turn that off, `WriteXFiles` and `WriteBinaryText` make the program write these files. The disc has no `LEVEL.TXT` and only three `.SCR`.

## GOB archive (0x4079e4 to 0x408414)

| Offset | Type | Meaning |
|---|---|---|
| 0 | char[4] | `AGOB` |
| 4 | u32 | 1 |
| 8 | 8 bytes | 0 |
| 0x10 | u64 | position of the index |

The index is a u64 with its size in bytes, a u64 with the number of records, and the records of 0x120 bytes: u32 flags (1: folder, 2: packed), u64
position, u64 stored size, u64 real size, char[260] name. A folder record points at another index. The disc uses neither folders nor packed entries:
folders are part of the name (`BLOB\ATK.GAV`). The records are meant to be sorted; the program does a binary search and falls back to a linear one.

## Colours

Files hold 16-bit colours: red in bits 10-14, green in 5-9, blue in 0-4, bit 15 without meaning. The program converts them to the format of the screen
while loading. The value `0x001F`, full blue, is transparent in pictures that are drawn with a key.

## TGA (0x42f10c)

Type 2 and type 10 (packed) with 16 bits per pixel, bottom row first, no palette. Some files have a TGA 2.0 footer, which does not matter. In type 10 a
packet may continue in the next row. The program also knows a type 0xCA (pixels behind a size field), which no file uses.

A picture becomes *keyed* if one of its pixels has bit 0 set, otherwise it is copied as it is. In both cases only `0x001F` is left out.

## Sprite pictures

GAV chunks and RLE files share this header of 36 bytes: u32 coding, u32 width, u32 height, s32 origin x, s32 origin y, 12 bytes without meaning, u32 size
of the data. The origin is the point inside the picture that is put on the drawing position; it can lie outside of the picture.

| Coding | Data |
|---|---|
| 0 | nothing to draw (one picture) |
| 1, 2 | rows of 16-bit colours, without and with the transparent colour |
| 3 | runs of u16 operation, u16 count. 0: skip, 1: `count` colours follow, 2: one colour follows, which is blended with the ground. 0x29A ends a row |
| 4 | runs of palette indices: u8 operation, count, data. 0: skip, u8 count; 1: skip, u16 count; 2: u8 count, indices; 3: u16 count, indices. A row ends when its width is reached |
| 5 | shadow: pairs of u8 skip and u8 length, until the width is reached |
| 6 | like 4, but only bits 0-1 are the operation. Bits 2-7 name a region of the body. Only the hero uses it. What each region stands for is open |

The program also has operations 3 to 5 for coding 3 (adding and subtracting colours). No file uses them. Four shadows have rows that do not fit
their width (see [Exceptions](#exceptions)); the program cuts them, and our reader does the same.

## GAV animation (0x411704)

Every chunk is char[4] name and u32 size. The file starts with `GAVF`, the file size, u32 version (4 or 5), u16 directions, u16 frames per direction.
16 directions mean 8 directions with twice the frames. Direction 0 is up (away from the viewer), then clockwise in steps of 45 degrees.

1. For each direction and frame `FRAM`: u16 number of parts, s16 x, y, z: how far the object moves in this frame. Then the parts (at most 8).
2. `FREL`, 18 bytes, one part. The first byte is its kind:
   - 1 picture: u16 flags (2: mirrored), s16 x, s16 y, u16 picture number. The origin is drawn at *object x - x*, *object y - object z - y*.
   - 2 sound: 4 bytes, char[13] name of a file in `SOUND`, filled up with blanks. It is played when the frame appears.
   - 3 body: u16 radius, u16 height of the cylinder for collisions.
   - 4 point: u16 number, s16 x, y, z. Places such as the muzzle of a gun.
3. `PALT`, 512 bytes: 256 colours. Seven files have none.
4. `GRPH` with u16 number of pictures, then a `GRHD` with a sprite picture for each.
5. Version 5 only, shadows in one of two forms:
   - `SADW`: u16 count, one record per frame of u16 unknown, s16 x, s16 y, u16 shadow number; then `GRPH` and `GRHD` like above.
   - `SHDW`: u16 count; for each frame `SBMP` with a sprite picture, s16 x, s16 y, s16 unknown.

The file has **no frame time**: every frame lasts one step of the game (0x410e58). A step takes at least 5 ticks of the 72 Hz clock (end of
0x42b11c), which makes 14.4 frames per second. The program goes to the next frame by itself; branches of the level file change that for single frames.
Scripts can stop it or set the variables `Action`, `Dir` and `Frame`.

## Fonts (0x42f790, 0x42f938)

`YAF`: u8 height, 128 times u8 width and u16 position in the strip, u16 width of the strip, then height x width colours. The program only asks whether a
pixel is 0 and draws the others in the current text colour. `PROG.FNT`: 8x8 pixels per character, one byte per row, lowest bit left. The file has 256
characters; the program reads the first 128.

## Level description (0x42875c, objects 0x413478 and 0x4113a8)

**Text form** (0x414b8c, 0x414d88): words separated by blanks, strings in quotes, `;` and `/` start a comment, case does not matter. `#define NAME VALUE`,
`#include FILE`, `#message TEXT`. The values of a keyword stand on the same line.

**Compiled form** (0x404d20 to 0x405708): u32 `FEFEFEFE`, u32 version 2, then the same sequence of words with a u16 tag in front of each:

| Tag | Value |
|---|---|
| FED1 | u32 number of the keyword in the current table, -1: end of file |
| FED3 | string: u32 length with the final 0, text |
| FED4 | optional number: u32 1 and s32, or u32 0 |
| FED5 | s32 |
| FED7 | float |
| FED9 | truth value as u32 |

The names of the tiles have no tag; each takes 64 bytes. There are two keyword tables, for the level and for the inside of `HANDLE` and `OBJECT`.

| Keyword | Values |
|---|---|
| `ID` | level number, also the name of its `.LVL` file |
| `LOADSCREEN` | loading picture; optionally x and y of the loading bar |
| `GRAVITY`, `STEPUP` | fall speed gained per step (default 2), height that characters climb without jumping (default 25) |
| `TILES` ... `ENDTILES` | 0, number of tiles, their files |
| `MAP n` ... `ENDMAP` | `TILEW`, `TILEH`, `WIDTH`, `HEIGHT`, then a line `MAP` with tile numbers for each row. 0 is an empty cell, 1 the first tile |
| `AREAMASK`, `AREAMASKOFS` | ARM file; the second moves its areas by x and y |
| `SCRIPT` | module with the global procedures |
| `CDTRACK` | track that plays as music |
| `RED`, `GREEN`, `BLUE` | ambient brightness, 0 to 1 |
| `POINTLIGHT` | number, x, y, z, red, green, blue, range |
| `HANDLE n` ... `ENDHANDLE` | a type of object, see below |
| `OBJECT [n]` ... `ENDOBJECT` | an object: `HANDLE`, `X`, `Y`, `Z`, `DIR`, `ACTION`, `FRAME`, `DESTACTION`, `PBMAGNET`, `RED`, `GREEN`, `BLUE`, `INIT` |
| `BACKDROP`, `HOR`, `VER`, `ENDBACKDROP` | present in every level, always empty, without effect |

`HANDLE` 0 is the hero, so his `OBJECT` is the start position. Inside of a handle:

| Keyword | Values |
|---|---|
| `SCRIPT`, `PERSISTENT` | module of the object; whether it stays loaded in the next level |
| `EVENTLOCAL`, `EVENTGLOBAL` | event and procedure, in its own module or in the global one. Events: 0 create, 1 destroy, 2 update, 3 strike, 4 struck, 5 draw, 6 restore, 7 rot, 8 muzzle |
| `SHADOWX`, `SHADOWY` | moves the shadow |
| `ACTION n FILE` | animation from a GAV file |
| `RACTION n m` | animation m backwards |
| `SACTION n m first count` | part of animation m; -1: all of it |
| `BRANCH`, `DBRANCH` | inside of an action: direction and frame, then the animation, direction and frame that follow. As direction, -1 stands for every one; negative frames count from the end. `DBRANCH` is the normal way, for example from the last frame back to the first. `BRANCH` is taken when a script has set `DestAct` to that animation |
| `INIT` | variable and value |

**The map has one layer.** What looks like a foreground are areas with masks (next section). The outline of the used cells limits the view (0x429de8);
there is no other camera data. The scripts choose what the view follows.

## Areas: ARM (0x412ff8)

Levels are thought in three dimensions: x and y on the floor, z upwards. A point appears on the map picture at **(x, y - z)**.

Header of 32 bytes: u32 version 7, u32 0, u32 number of areas, u32 number of way points, 16 bytes 0. An area takes 0x1B0 bytes:

| Offset | Type | Meaning |
|---|---|---|
| 0x00 | s16[4] | bounds: left, top, right, bottom |
| 0x08 | s16[2] | lower and upper height |
| 0x0C | u8 | number of points |
| 0x0D | s16[2] each | points of the polygon, room for 30 |
| 0x85 | u16 | id for scripts, 0: none |
| 0x87 | u32 | not 0: only a trigger, does not block |
| 0x8B | u32 | not 0: light area |
| 0x8F | u8[3] | colour of a light area |
| 0x9F | u8 | mask: 0 none, 1 or 2 present |
| 0xA0 | s16[4] | mask on the map: left, top, right, bottom; right and bottom are exclusive |
| 0xA8 | u16[2] | bytes of run data, rows |
| 0xB4 | double each | slope of each side |

If there is a mask (and the area is no light), its data follows the record: a u16 per row with the start of its runs, then the runs as u8 lengths, shown
and hidden in turn, starting with a shown run that is often 0 long. The runs of a row add up to right - left. One row more than bottom - top is stored;
the program does not use it (0x401b64).

| Kind | Effect |
|---|---|
| solid | Blocks movement, its upper side can be stood on. **Occlusion:** when an object is behind the area or below its upper side, the program draws the map pixels of the mask again over the object (0x40e004, 0x40dea4) |
| trigger | Scripts notice who is inside. Solid areas can have an id and serve as triggers too |
| light | Replaces the ambient colour for objects inside. The first one that fits counts (0x410130) |

Areas with id 999 lift the hero to their upper side (stairs and edges); `JOHN.X` does that.

After the areas come the way points, 24 bytes each: s16 x, y, z, u16 number of links, u16[8] linked points. Links go in both directions.

**Light of objects.** The colours of an object's palette are multiplied by a brightness: ambient or light area, plus the object's own `RED GREEN BLUE`, plus
point lights. A point light counts as *colour x range / (range + distance)* up to a distance of five times its range. Lights add up like
*1 - (1 - a)(1 - b)*. The map itself is never lit.

## Scripts (0x419cb4, compiled form 0x42c008 to 0x42c254)

A module has up to 256 strings and 64 procedures. The compiled form holds the strings (u32 length, text; length -1: none) and then for each procedure a
u32, 0 if it does not exist, otherwise 1 followed by u32 number of words and the u16 words. Strings that the source did not define have the three bytes
`9E 0F C9`, a leftover of the tool.

An instruction is: source line, operation (0 to 195), arguments. Operations with a variable number of arguments have the number first. The names and
argument numbers are a table at 0x4468d0. `IF` (0) holds two values with a comparison between them (1 `<`, 2 `>`, 3 `==`, 4 `!=`, 5 `<=`, 6 `>=`) and the word to
go to if it is false; operation 1 is the jump of `ELSE` and `WHILE`, operation 2 is `GOTO`.

Arguments from 20000 on are variables:

| Numbers | Name | Meaning |
|---|---|---|
| 20000-20099 | `L0`-`L99` | of the object |
| 20100-20109 | `P0`-`P9` | parameters of the procedure |
| 20400, 20450 | `Joy...`, `Mouse...` | input devices |
| 20500 + scan code | `kb...` | key is down |
| 20628 + scan code | `kbChg...` | key was just pressed |
| 21000-21499 | `G0`-`G499` | game wide; from 400 on for short use |
| 22000, 23000 | `X`, `TgtX` ... | fields of the object and of its target |

`ijh-resources script OBJECTS/JOHN/JOHN.X` prints a module as source text. It takes the names from the texts in `SCRIPT.GOB`. `compile_script` reads such
text; for all 166 modules the result has the same instructions as the original.

Files that scripts name: `LOADBMP` and `LOADSOUND` (third argument is the string), `PLAYMOVIE`, `PLAYRATEDMOVIE` (two versions), `NEWLEVEL`.

## Level state and saved games (0x4281c4, 0x40cc6c, 0x40d0f4, 0x419454, 0x4298c0)

`nnnnn.LVL` holds the state of a level that the hero has left; nnnnn is its number. In this order: u16 level number, double gravity, u16 step-up, the maps with
outline and tiles, s32 CD track, u8[3] ambient colour, s32 x and y of the view, the objects that the view follows, the marker `BO`, the objects, the
areas, the light areas, the point lights, the way points, the variables `G0` to `G499` as s16, the loaded pictures and sounds with their slots, the
drawing buffers. There is no version number. An object record has position, speed, size, handle, animation, frame, `L0` to `L99` and the way it is walking.

`SAVE\nnnnn\SAVE.SAV`: u16 length and name of the saved game (at most 80 characters), a picture of 80x80 pixels in the format of the screen (565), u16 length and
path of the level, then a level state as above. The `.LVL` files of the visited levels lie in the same folder. The health of the hero is `L9` of the object
with handle 0; ammunition and items are `G140` to `G171`.

## Exceptions

`ijh-resources validate` reads all entries of all 25 archives without an error. It notes seven oddities:

| File | Note |
|---|---|
| `OBJECTS\DRAGFLY\DIE.GAV` shadow 50, `CAVEPOS\BLOB\DIE.GAV` shadow 45, `KEEP2\BLINDK\ATK.GAV` shadow 87, `KEEP2\GINQUIZ\FLP.GAV` shadow 29 | rows do not fit the width; drawn like the original, cut at the edge |
| `OBJECTS\FISHMON\BHT.GAV` | table of shadows without pictures; treated as no shadow |
| `ARCHIVE\GFR.GAV` picture 4 | coding 0, nothing to draw |
| `LTEMPLE\GOLM\STD.RLE` | file of 0 bytes; empty picture |

## Open

- Meaning of the regions in coding 6, of the first word of a `SADW` record and of the last one of `SBMP`.
- Difference between masks of kind 1 and 2 (two areas have kind 2).
- Packed GOB entries and GAV version 3: the program has code for them, this disc has no example.
