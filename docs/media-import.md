# Importing the original game

ijh-native needs your own copy of Iron John Hawk: The Shards of Power. It reads the copy and never changes it. No other program has to be installed, no disc image has to be mounted, and nothing from the medium is run.

```
ijh-native --import-media PATH
```

| PATH | Notes |
| --- | --- |
| `.cue` or `.bin` | Choose either; the other one is found next to it. This is the only image format with the music. |
| `.iso`, and `.img` or `.mdf` images | The content decides, not the name. An ISO image has no music. |
| `.rar`, `.zip`, `.7z` | With a disc image, the disc's folders or an installed game inside. An archive in an archive has to be unpacked first. |
| `/dev/sr0` or another drive | Data and music. **UNVERIFIED**: no drive was available for a test. |
| a mounted or copied disc | The folder, or `SETUP.EXE` or `AUTORUN.EXE` in it. A mounted CD gets its music from the drive. |
| an installed game | The folder, or `IJWIN.EXE` in it. Its saved games come along. |

`--import-iso`, `--import-cue`, `--import-archive` and `--import-installer` do the same but refuse other kinds. `--game-dir DIR` chooses the folder in which the new installation is made. Without it the game goes to `$XDG_DATA_HOME/ijh-native/installations/ij980826`.

## Missing files

- A CUE sheet without its data file is an error that names the file.
- A CUE sheet without some audio files imports the game without those tracks and says so.
- A BIN file without its CUE sheet: for the known disc the track table is built in, and the music is imported. For any other image only the sheet says where the music lies, so the game is imported without it and the message names the missing sheet.

An import that lacks parts succeeds, lists them and ends with exit code 9. `--import-media A --supplement B` or, later, `--supplement-installation B` adds what is missing from another original. Only files identical to those of the original disc are added. For music the length decides, because drives read audio with different offsets.

## What the import does

1. It recognises the medium by content, checks that the data are those of the known version (see [executable-versions.md](executable-versions.md)) and the free
   space. The original program and its DLLs are copied when they are there; the game does not need them.
2. It writes everything below a locked folder `ijh.staging-…` next to the destination, and hashes every written file.
3. It writes `manifest.json` with the path, size and SHA-256 of every file and the origin.
4. One rename makes the installation visible. Until then a cancelled or failed import leaves nothing behind. What a crash leaves is removed at the next start.

Names in archives and images that lead out of the destination end the import. An equal import is recognised and not made twice.

## Checking and repairing

| Command | Effect |
| --- | --- |
| `--inspect-media [PATH]` | what a medium holds; without PATH the discs in the drives |
| `--validate-assets` | every file present, right size, readable; the original program by content, if there is one |
| `--verify-installation` | SHA-256 of every file |
| `--repair-installation [PATH]` | restores bad files; without PATH from the medium of the import |
| `--import-media PATH --replace` | imports again over the existing installation |
| `--list-installations` | imported, registered and found installations |

Repair and reimport leave `SAVE`, `IronJohn.INI` and unknown files alone. On a reimport the old `SAVE` folder stays as a whole.

Exit codes: 0 success, 1 read or write error, 2 wrong options, 3 not found, 4 not the game or damaged, 5 no space, 6 already imported, 7 files missing or damaged, 8 unsupported version of the game, 9 intact but incomplete, 130 cancelled.

## Limits

- A packed disc image is unpacked before the import, so it needs room for the image and the game: about 1.5 GB for the known disc.
- RAR 3 and 4 archives are read by our own code, because libarchive (3.8.11) fails on both archives this was developed with. Archives in several parts, with a password, or made by RAR 2 have to be unpacked first. RAR 5, ZIP and 7z are read by libarchive.
- Repairing the music from a drive or another image can fail although it sounds the same, since a repair needs the exact bytes.
- Installations used in place are never changed.
