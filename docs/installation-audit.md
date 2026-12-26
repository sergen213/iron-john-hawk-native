# The installed game

The original setup copies the disc's folders into one folder and writes a small settings file. The import makes the same layout without running the setup.
`ijh-native` uses the data only; it opens neither the program nor the DLLs.

| Path | Origin on the disc | Files |
| --- | --- | --- |
| `IJWIN.EXE` | `PROGRAM` | the program |
| `mss32.dll`, `smackw32.dll` | `PROGRAM` | Miles Sound System and Smacker, imported by the program |
| `Jvcunins.dll`, `PMPRO16.DLL`, `PMPRO32.DLL`, `WDIR16.DLL`, `WDIR32.DLL` | `PROGRAM` | not imported by the program |
| `prog.fnt`, `comicb.yaf`, `comicw.yaf` | `PROGRAM` | fonts; the program has an error message for each |
| `MISC.GOB`, `Objects.gob`, `SCRIPT.GOB` | `DATA` | archives |
| `sound/` | `DATA/sound` | 297 WAV files |
| `levels/` | `levels` | 22 archives |
| `VIDEOS/` | `VIDEOS` | 39 Smacker films |
| `SAVE/` | `SAVE` | saved games |
| `music/track02.wav` to `track10.wav` | CD audio | made by the import; the original plays the CD |
| `manifest.json` | none | written by the import |

Names keep the spelling of the disc, which mixes upper and lower case. The program asks for them in other spellings (`LEVELS\1BEACH\...`, `SOUND\CLICK1.WAV`), so every lookup has to ignore case.

## What the original expects from Windows

- Libraries: `KERNEL32`, `USER32`, `ole32`, `DINPUT`, `smackw32`, `mss32`.
- `IronJohn.INI` next to the program, section `[Paths]`. Known keys: `WRKPath`, `TMPPath`, `SAVPath`, `CDDPath`, `LCDPath`, `LHDPath`, `SMKPath`, `VBEPath`. An installed copy from 2005 has only `CDDPath=.\`. The import writes no such file; ijh-native provides its content.
- The path of the CD in `CDDPath`, which the setup writes. That it streams levels and films from there is inferred from the key and the setup's script. With everything imported, nothing has to be read from a disc.
- Music as CD audio, through the redbook functions of the Miles library.

## `SAVE` on the disc

The publisher shipped six saved games. Each slot is a folder with `SAVE.SAV` and one `.LVL` file per visited level.

| Slot | Name in the file | `.LVL` files |
| --- | --- | --- |
| `00000` | BUZZ SAW | 19 |
| `00001` | WRATHROC | 8 |
| `00002` | SKULL-EN | 13 |
| `00003` | SCORPION LAIR | 7 |
| `00004` | THE CLIFF | 4 |
| `00005` | COUNTDOWN | 17 |

`SAVE.SAV` starts with a 16-bit length and the name, followed by data that looks like a 16-bit picture. These names were read by eye and the rest of the format is not covered here.

The import copies these slots as they are. An installed game brings its own `SAVE` along. From then on the folder belongs to the player: it is not compared, repaired or overwritten.
