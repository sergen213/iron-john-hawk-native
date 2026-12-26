# Saved games

`ijh-native` uses the saved games of the original program. Its routines are rewritten after the original's and keep the same layout, so files can be copied in
both directions. Automatic saves, backups and safe writing are described in [checkpoint-system.md](checkpoint-system.md).

Marks: **run** = seen with the real program (tests in `tests/game`), **code** = read in the program, not provoked. The addresses are
those of the original. The runs marked here were made up to version 0.1.2, with the original's routines.

## Files

| Path in the save folder | Contents |
|---|---|
| `SAVE/00000` to `SAVE/00005` | the player's six slots; the dialogs of the program know no others |
| `SAVE/00100` to `SAVE/00119` | automatic saves of `ijh-native`, same format |
| `SAVE/nnnnn/SAVE.SAV` | name, picture, path of the level, state of the level the hero is in |
| `SAVE/nnnnn/lllll.LVL` | state of every other level that he has left; lllll is its number, 101 to 803 |
| `IJDATA/` | working folder of the running game: the `.LVL` files so far, copies of archives |

[resource-formats.md](resource-formats.md) has the layout of both file types; `src/formats/save.h` reads them, and
`ijh-resources inspect SAVE/00000/SAVE.SAV` shows one.

The files have **no version number and no checksum**. What can be checked: the lengths, the marker `BO` in front of the objects, the lists of free
slots, and that the file ends exactly behind the last list. `parse_saved_game` does all of this. The picture is stored in the pixel format of the
screen; it is 565 here and in the six games of the disc.

There is nothing else that lasts: no passwords, high scores or unlocked levels, and no difficulty setting. `IronJohn.INI` holds the options.

## When the program reads and writes

| Moment | What happens | |
|---|---|---|
| New game, or a slot is loaded (0x427fd0, 0x429ad8) | `*.LVL` in `IJDATA` is deleted; loading copies those of the slot there, then reads `SAVE.SAV` | run |
| Leaving a level (end of a step in 0x42b11c) | its state goes to `IJDATA\lllll.LVL` (0x4281c4) | run |
| Entering a level (0x428ff4) | if `IJDATA` has its file, the level continues from it, and the file is deleted | run |
| Save in the inventory (0x4297d8, then 0x4298c0) | the dialog only makes a request; the slot is written at the end of that step | run |
| Leaving to the main menu (0x42a3f0) | `*.LVL` in `IJDATA` is deleted | code |

The hero's health and items go to the next level through a buffer in memory, not through a file (global procedures 49 and 50). The first step of the new
level reads it.

After the hero's death the program returns to the main menu. It has no checkpoint of its own.

### Writing a slot (0x4298c0)

1. Delete everything in the slot's folder.
2. Write `SAVE.SAV`.
3. Copy all `*.LVL` from `IJDATA`.

The results of writing and copying are ignored (code). In the original, a crash or a full disk in between therefore leaves the old game deleted and the new
one cut off, or without some levels, which then begin anew. If `SAVE.SAV` cannot be created, the program ends. It also ends when the load or save dialog
lists a slot whose name or picture is cut off.

`ijh-native` differs only here: the routine writes into another folder, which replaces the slot when it is complete, and damaged slots are listed as empty.
The files are the same. A slot written with our changes and one written seconds later with the original code in place had the same files with the same
sizes, equal `.LVL` files, and an equal `SAVE.SAV` up to the list of objects; 139 of 189190 bytes differed.

## Saved games of the disc

The disc has six of them, in levels 801, 304, 502, 303, 201 and 602. They appear in the load dialog until the player saves to the same number. From then on
only the player's folder counts. The two are never mixed, or a new game would continue with levels of the disc's game. The disc's files are never written.

## What was checked

`IJH_GAME_DIR=<game folder> ctest -R '^saves\.'` runs the program without a window. Without the variable these tests are skipped.

| Check | Result |
|---|---|
| Save, quit, load in a new process in 101, 201, 302, 501, 601, 802: level, position, health, items and ammunition, then save again with an equal map | PASS |
| Only with the menus: new game, save, quit, load, next level, overwrite, quit, load | PASS |
| All six games of the disc load from the menu: level, position, health | PASS |
| Without automatic saves the slots hold exactly `SAVE.SAV` and the left levels | PASS |
| Doors, triggers, defeated enemies and running scenes | UNVERIFIED one by one; they are part of the same state |
| Saved games from here in the original on Windows | UNVERIFIED |
