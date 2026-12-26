# Automatic saves, backups and safe writing

All of it is in `src/game/saves.cpp`. Every state is written and read by the game's own routines
([save-compatibility.md](save-compatibility.md)); there is no second format and no memory snapshot.

## Automatic saves

`gameplay.autosaves = N` in `config.ini` (launcher: Saves) keeps the last N entries into a level, at most 20. 0 turns them off, which is the default and
the Classic behaviour.

- A new game and every level change are saved, a loaded game is not.
- The slots are 00100 to 00119, apart from the player's 00000 to 00005. The oldest one is replaced. If N was lowered, the surplus goes with the next save.
- The name is, for example, `Auto 101 South Beach`. Levels without a title on their loading picture are named after their folder.

**When.** Between two steps of the level (before 0x42b11c), five steps (0.35 s) after the entrance or later. By then the control script has placed the hero
and given him his items. The save waits as long as the player could not save either, or something else is going on:

| Condition | Where |
|---|---|
| the hero lives and is not dying | object 0: `L9` > 0, `L44` = -1 |
| no scene holds him, no help page, inventory allowed | `G300` = 0, `G302` = 0, `G310` ≠ 0 |
| no dialog, inventory or film | 0x445ff0, 0x4467fc, the film player |
| no save, load, level change or end requested | 0x512374, 0x51236c, 0x5123f0, 0x512464 |

If that does not happen before he leaves the level, there is no save of this visit.

**Time.** The program writes the files in 11 to 18 ms in the first levels and in 58 ms with 19 visited levels; a step lasts 69 ms. Waiting for the disk
happens in another thread. If the game is ended in this moment, the older automatic save stays.

### Load dialog

The original dialog shows six slots. If there are automatic saves, a seventh row, "Automatic saves", turns the page: 6 per page, newest first, then back to
"Your own saves". It is an entry like the others; tried with mouse and keyboard, UNVERIFIED with a controller. The save dialog is unchanged, so automatic saves cannot be overwritten by
hand. With N = 0 the load dialog is the original one; existing automatic saves can then still be loaded with `--load`.

## Starting in a saved game

`ijh-native --load N` skips intro and menu and answers the program's load dialog with slot N: 0 to 5, or 100 to 119. The disc's games work too. If the slot
cannot be read, the program says so and ends with status 1. After the hero's death this, or the load dialog, is the way back to the last level entry.

## Safe writing

Each save goes through these steps, whoever asked for it:

1. Test that the space is there. The original ends itself when it cannot create the file.
2. The program writes the complete slot to `<save folder>/.saving/nnnnn`.
3. Check the result: `SAVE.SAV` parses to its last byte, and every `.LVL` file has its full size.
4. If a slot of the player is about to be replaced, make a backup.
5. Bring the files to the disk (`fsync`), then exchange the two folders in one operation (`renameat2`, `RENAME_EXCHANGE`).

If a step before the exchange fails, the old slot is untouched and a message says why. A failed automatic save shows it once per session, then only in the log. A
killed process leaves the old or the new slot; the next start removes `.saving`.

Some file systems (FAT, some network folders) cannot exchange folders. There the old folder is moved to `.saving/old` first, and the next start moves it back if
the process ended between the two steps. The save folder and `SAVE` in it have to be on the same file system.

## Backups

Before a slot of the player is replaced, all his slots are kept as

    <data folder>/save-backups/YYYYMMDD-HHMMSS.uuuuuu-save-auto/SAVE/0000N/...

This is the layout of the launcher's own backups. It lists and restores them (Saves, Backups), and restoring means going back to all slots of that moment. The files are
hard links to the slots, so a backup costs almost no space; on another file system they are copied. The newest 10 with this ending stay, others are
never touched. The program does not see this folder. If a backup cannot be made, the log has a warning and the game is saved all the same.
Automatic saves are not part of backups.

## Tests

`tests/game/saves_test.cpp` uses made-up files, `tests/game/saves_game_test.cpp` the real game. The results are from version 0.1.2 and before.

| Check | Result |
|---|---|
| 101, 103, 104, 103 with N = 3: slots, names, order, items; loading from the second page | PASS |
| No automatic save while the hero is dead | PASS |
| `SIGKILL` at four moments of a real save, and 40 times at any moment of the exchange: a complete slot, and the next start works | PASS |
| Disk full: file size limit in the test; once by hand with a full 18 MB tmpfs | PASS |
| Backup of an overwritten slot, at most 10 | PASS |
| `--load` with good, damaged and missing slots | PASS |
| Power failure; file systems without exchange (only the recovery step is tested) | UNVERIFIED |

## Not there

There is no quick save key and no saving in the middle of a scene: the program itself does not offer it, and nobody has checked that such a state can be restored.
