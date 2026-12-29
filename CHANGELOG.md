# Changes

## 0.2.0 (2026-12-28)

First version without the original program.

**Changed**
- The game is now a native Linux program of its own. It no longer needs `IJWIN.EXE` or the DLLs of the disc, only the game's data: levels, pictures, texts, sounds,
  films and music

**Fixed**
- With OpenGL on Mesa, the usual driver for AMD and Intel graphics, the picture was upside down. This has been so since 0.1.0; Vulkan, which is tried first, was right

**The same as before**
- Your saved games, all 22 levels and all options
- The rules, speed and look of the game. They were compared with the original; sound and music have not been checked by ear yet

## 0.1.2 (2026-12-24)

First public release.

**Changed**
- The main menu fills the whole window in every shape, without bars or soft sides (Enhanced)

## 0.1.1 (not released)

**Fixed**
- The main menu stood at the left edge of a wide window after the opening film, with a strip of the film beside it
- The mouse pointer was slow and lagged behind in the enhanced picture; it now moves like the one of the desktop
- Turning with the mouse was slower the larger the window was
- The pointer could leave the menu in a wide picture
- A new menu page could appear late on a busy computer

**Changed**
- Menus continue softly to the edges of the window instead of black bars (Enhanced)

## 0.1.0 (not released)

First version.

**Game**
- Runs the original program of the 1998 disc on Linux without Wine
- Music from the disc, all sounds and films
- Classic look, equal to the original
- Start in a level (`--level`) or a saved game (`--load`)

**Enhanced picture**
- Backgrounds, figures, shadows, menus and display enlarged 2 to 4 times
- Smooth movement and camera at any refresh rate
- Wide picture from 16:9 to 32:9 that shows more of the map
- Light from shots, explosions and fire on the ground
- Soft shadows and contact shadows
- Gamma, contrast, saturation and sharpness

**Controls**
- Controllers in the game and in all menus
- Own keys, mouse buttons and controller buttons

**Saved games**
- Written safely, with backups
- Optional automatic saves at level changes

**Around it**
- Launcher in English, German and Turkish
- Import from CD, disc image, archive or installed game, with check and repair
- Viewer for the files of the game (`ijh-inspector`, `ijh-resources`)
