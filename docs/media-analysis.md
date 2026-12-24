# Original media

What was found on the media this project was developed with. Checksums identify files; no content of the game is in this repository.

## Files

| File | Size | SHA-256 | What it is |
| --- | --- | --- | --- |
| `IJ980826.bin` | 780,654,672 | `e899985fa14e29280eac8bfcd03b2e942dcaa704343b1211acca0c8ae7fbced0` | raw image of the original CD |
| `IJ980826.cue` | 443 | `c3fbbd073d770e2b9c38e93b087d91a322ae4f34a379f273ec622c2213c0148f` | its track table |
| `Iron_John_Hawk_The_Shards_of_Power_ISO.rar` | 431,592,685 | `5fb36cc30c858235aef69ddf58fee9070c7e6ae138f95b76da264b86313c957e` | RAR 4 archive of the two files above |
| `Iron_John_Hawk.rar` | 111,207,615 | `c7b46d97fbdd22598b3d1c11685dacc09372159bcae6aeefa0c7349fcc4b5312` | RAR 4 archive of an installed game of 2005 with reduced content ("rip") |
| `Iron_John_Hawk_fix.rar` | 246,049 | `676ec520ced922cf1841d0c3cfa542ceb08f5095a9be28caf8f9e4f4726f0f71` | a changed `ijwin.exe` and a window tool; no game data, never used |

## The CD

Mixed mode, one session, 331,911 sectors. The volume is named `IJ980826` and was created on 1998-08-26 at 17:11:05. It is ISO 9660 with Joliet names, 777 files, 268,224 sectors.

| Track | Kind | First sector | Length |
| --- | --- | --- | --- |
| 1 | MODE1/2352 | 0 | 268,528 sectors |
| 2 | audio | 268,528 | 2:27 |
| 3 | audio | 279,557 | 1:46 |
| 4 | audio | 287,504 | 1:06 |
| 5 | audio | 292,435 | 1:21 |
| 6 | audio | 298,497 | 1:51 |
| 7 | audio | 306,811 | 1:03 |
| 8 | audio | 311,534 | 1:06 |
| 9 | audio | 316,484 | 1:53 |
| 10 | audio | 324,925 | 1:33 |

The sheet has no `INDEX 00`, so the two silent seconds before a track are at the end of the track before it.

| Folder | Files | Bytes | Content | Imported |
| --- | --- | --- | --- | --- |
| `PROGRAM` | 11 | 813,672 | program, its libraries, fonts | yes, to the game folder |
| `DATA` | 300 | 34,796,013 | `MISC.GOB`, `Objects.gob`, `SCRIPT.GOB`, 297 sounds in `sound` | yes, to the game folder |
| `levels` | 22 | 349,582,288 | level archives in eight chapters | yes |
| `VIDEOS` | 39 | 132,463,124 | Smacker films | yes |
| `SAVE` | 74 | 12,367,480 | six saved games, see [installation-audit.md](installation-audit.md) | yes |
| `DirectX` | 277 | 16,215,962 | DirectX 5 setup | no |
| `Drivers` | 36 | 457,997 | drivers of the time | no |
| (root) | 18 | 1,573,596 | InstallShield setup, `AUTORUN.EXE`, icon | no |

The game files lie on the disc uncompressed. The InstallShield cabinets (`data1.cab`, `_sys1.cab`, `_user1.cab`) hold only files of the setup, so nothing has to run or be unpacked to install the game. `SETUP.EXE` is a 16-bit program; `AUTORUN.EXE` is a 32-bit one.

Language: English. Region: North America is an assumption from the publisher, JVC Digital Arts Studio Inc.; nothing on the disc states a region.

## The rip

Compared file by file with the disc:

- Levels, sounds, libraries, fonts and the three main archives are identical.
- `ijwin.exe` differs in four bytes, see [executable-versions.md](executable-versions.md).
- 38 of the 39 films are 581-byte stand-ins. `INTRO.SMK` has 957,352 bytes instead of 22,090,760.
- There is no CD audio.
- In `SAVE/00000` the 19 level files are missing and `SAVE.SAV` is another one.
- Added by third parties: `ATM.DLL`, `CLASS.NFO`, `old-games.nfo`, `LOAD.LOG`, `IronJohn.INI`, `Uninst.isu`. None is imported.
