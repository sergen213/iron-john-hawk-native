# Iron John Hawk Native

Play your own copy of *Iron John Hawk: The Shards of Power* (JVC Digital Arts, 1998) on 64-bit Linux, without Windows, Wine or Proton. This is a native Linux
port: the whole game is rewritten as our own C++ and compared with the original, so it plays like in 1998. It needs only the data files of your copy and never
opens the original EXE or a DLL.

**No game files are included.** You need the original disc or a copy of it.

> The port is in the development state and not released yet. **The released version 0.1.2 still runs the original program from your disc.** Both are early
> versions: the game starts and can be played; nobody has played all levels through yet. See [COMPATIBILITY.md](COMPATIBILITY.md) and
> [KNOWN_ISSUES.md](KNOWN_ISSUES.md).

## What you need

- Linux on a 64-bit Intel or AMD processor, glibc 2.38 or newer (for example Ubuntu 24.04)
- A graphics card with Vulkan or OpenGL
- About 0.7 GB for the game, and up to 4 GB for enlarged pictures if you use them
- One of these: the CD, its image (`.cue` with `.bin`, `.iso`), an archive with the disc or the installed game (`.rar`, `.zip`, `.7z`), or an installed game

Only an image with a `.cue` sheet, or the CD, brings the music along.

## Installation

1. Get `iron-john-hawk-native-….AppImage` from the [releases](https://github.com/sergen213/iron-john-hawk-native/releases), make it executable and start it. That is 0.1.2; for the port, [build it yourself](BUILDING.md).
2. The launcher asks for your disc, image or folder. Choose it and wait for the import. Your copy is only read, never changed.
3. Press **Play**.

In a terminal: `ijh-native --import-media PATH`, then `ijh-native`. [Everything about the import](docs/media-import.md)

## How it looks

| Preset | Picture |
|---|---|
| Classic | As in 1998, only larger. The reference for everything else |
| Enhanced Low | Wide picture and smooth movement |
| Enhanced Medium | Also enlarged pictures (2 times), soft shadows, light from shots and fire |
| Enhanced High | Enlarged 3 times, stronger light |
| Enhanced Ultra | Enlarged 4 times, strongest light |
| Steam Deck | Made for 1280x800 |

Every setting can be changed by itself, and none of them changes the saved games. The enhanced picture appears 0.07 seconds later than the classic one. Pictures are enlarged while you play and
then kept; `ijh-native --generate-enhancements` does all of them in advance.

## Controls

W A S D or the arrow keys, mouse to turn and shoot, Space to jump, I for the inventory. Controllers work everywhere, and all keys can be changed.

- [Keyboard and mouse](docs/controls.md)
- [Controllers and Steam Deck buttons](docs/controller-support.md)

F10 shows the performance, F11 switches full screen, F12 takes a picture of the screen.

## Good to know

- The game shows 14.4 new animation drawings a second, like the original. Enhanced makes movement smooth, not the drawings.
- The game does not pause when you change to another window.
- "End the game" in the inventory ends it at once, without a question.
- Nine films that the game asks for are not on the disc. It goes on without them.

## Problems

`ijh-native --self-test` checks your computer. `ijh-native --safe-mode` starts with the simplest settings. `ijh-native --export-diagnostics FILE` writes a report without personal data and
without game data, which you can attach to a bug report. The log is in `~/.local/state/ijh-native/logs`.

## More

| | |
|---|---|
| [All documents](docs/README.md) | how the original works, how this program works |
| [BUILDING.md](BUILDING.md) | compile it yourself |
| [CONTRIBUTING.md](CONTRIBUTING.md) | help |
| [CHANGELOG.md](CHANGELOG.md), [ROADMAP.md](ROADMAP.md) | what is new, what is open |
| [TEST_RESULTS.md](TEST_RESULTS.md), [PERFORMANCE.md](PERFORMANCE.md) | what was tested and measured |

## Legal

The program is free software under the [GPL-3.0](LICENSE); parts by others are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

This project is not connected with JVC, the makers of the game or anybody else who holds rights to it. It contains no files, pictures, sounds or texts of the game. Names are used only to
say what the program is for. Use a copy that you own. Enlarged pictures and imported files are made from the game; do not pass them on.
