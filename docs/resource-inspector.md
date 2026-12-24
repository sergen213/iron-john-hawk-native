# Inspector

`ijh-inspector` shows what is inside of your own copy of the game: files, pictures, animations, sounds, films, scripts, whole levels and saved games. It is
a tool for developers with English texts only. It uses the readers of the game host (`src/formats`), its enlarger (`src/enhance`), its film decoder
(`src/video`) and its sound mixer (`src/audio`), so what you see is what the host reads.

**The game folder is only read.** The program writes in two cases: when you export files to a folder of your choice, and when you save settings.

## Start

```
ijh-inspector [--game-dir FOLDER] [--page NAME] [--theme light|dark] [RESOURCE]
```

- Without `--game-dir` it opens the game that ijh-native is set to. Without one it asks for a folder. You can also drop a folder on the window.
- `--page`: `resources`, `pictures`, `animations`, `sounds`, `films`, `scripts`, `levels`, `collision`, `lighting`, `enhancement`, `saves`, `report`.
- `RESOURCE` is a name as the game uses it, for example `LEVELS/1BEACH/BEACH/LEVEL.TXT`, or the path of a saved game anywhere.
- `--config-dir` and `--data-dir` are those of ijh-native. The inspector keeps its own settings in `inspector.ini` in the settings directory.

The launcher starts it from the page *Tools*.

## Pages

| Page | What it shows |
|---|---|
| Resources | All files in folders and archives, with search and a filter for the type. Details and a check, contents as text, bytes, and which file names which. *Export* copies the chosen files or folders |
| Pictures | Tiles, screens, `RLE` pictures and fonts: with or without the key colour, alpha alone, five backgrounds, origin, most used colours |
| Animations | Frames of each direction with shadow, origin, borders, collision body, named points, onion skin and palette. Plays at the 14.4 steps per second of the game or at another speed |
| Sounds | Waveform, length, loudness, playback, and who uses the sound |
| Films | Every single frame, playback with sound |
| Scripts | Source text, or the instructions with their positions. Search in one or in all scripts; list of procedures and named files |
| Levels | The whole map with layers that can be switched, see [level-inspector.md](level-inspector.md) |
| Collision | Upper sides of solid areas coloured by height, bodies, and the point where each object stands with the way down to the floor |
| Lighting | Light areas, point lights, height and depth of the picture, the brightness an object would have at each place, and a test light. Original and enhanced side by side |
| Enhancement | A picture, frame, shadow or map tile next to its enlarged form. Algorithm, factor, kind, colour settings, time and speed. Settings can be saved under a name |
| Saved games | `SAVE.SAV` and `.LVL` files of the game, of ijh-native or from another place: picture, state, all variables with their names, objects in their saved places |
| Report | Damaged files, files that are named but not there, and oddities. *Copy as text* takes it into a bug report |

Keys: `Ctrl+1` to `Ctrl+0`, then `Ctrl+Shift+1` and `Ctrl+Shift+2`, open the pages; `Ctrl+F` goes to the search, `Ctrl+O` opens another folder. In every picture: wheel or
`+` and `-` zoom, `0` shows all, `1` is the original size, dragging or the arrow keys move. Animations and films: space plays, `,` and `.` step.

## Export

Choose files or folders on the page *Resources* and press *Export*. A search or type filter limits what is taken from a folder. You choose the target folder;
the inspector refuses the game folder and links that lead into it. Files are copied as they are, or pictures, fonts and first frames as PNG. These
files belong to the makers of the game. Keep them for yourself and never add them to the repository.

## Limits

- It shows files, not a running game. Nothing can be changed.
- Films inside of an archive are not played; the known disc has them as loose files.
- Speeds on the page *Enhancement* are for one processor core and this picture. The game enlarges in the background and keeps the results.

## Code

`src/inspector` has parts without widgets and one file per page:

| File | Purpose |
|---|---|
| `library.h` | The opened folder, references, report, export |
| `scene.h` | A level prepared for drawing, and the program's rules for covering, floor and light |
| `session.h` | Worker threads. `run()` gives work to the thread that may read the game files; a newer request replaces the older one |
| `widgets.h`, `level_view.h`, `hex_view.h` | Shared views |
| `*_page.cpp` | The pages, made when they are first opened |

Colours and icons come from the launcher (`src/launcher/look.cmake`). `-DIJH_BUILD_INSPECTOR=OFF` leaves the program out.

Tests are in `tests/inspector`. Most use made-up files; those named `RealGame` need `IJH_GAME_DIR` and open every kind of file and all 22 levels.
`inspector_capture GAME OUTPUT [light|dark] [1280x800]` draws all pages into PNG files.
