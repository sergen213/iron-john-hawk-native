# Steam Deck

**Nobody has tried ijh-native on a Steam Deck yet.** This page says what is prepared and what has to be checked.

## Prepared

| | |
|---|---|
| Screen | 1280x800 is exactly twice the 640x400 of the original, in both directions. No black borders, no uneven pixels |
| Preset `deck` | Factor 2, light `low`, soft shadows, contact shadows 20, smooth camera. `--preset deck` or the launcher |
| Controls | Every screen of the game can be used with the buttons; back buttons can be assigned ([controller-support.md](controller-support.md)) |
| Launcher | Can be used with the controller; dark and light look |
| Typing | Saving a game needs no keyboard |
| Import | Reads images and archives without other programs or a terminal |
| Pause of the device | The clock of the game goes on without catching up ([timing-analysis.md](timing-analysis.md)) |
| Sound device lost | Changes to the default device |

## Installing

1. In desktop mode copy the AppImage and your disc image to the Deck.
2. Make the AppImage executable and start it. Import the game.
3. In Steam choose *Add a Non-Steam Game* and pick the AppImage. Choose the layout *Gamepad*.

SteamOS mounts AppImages only with FUSE; otherwise set `APPIMAGE_EXTRACT_AND_RUN=1`.

## Saving power

- Set `display.fps_limit` to 60 or lower. Movement between steps needs a new picture for each refresh; Classic draws only 14.4 a second.
- `ijh-native --generate-enhancements` on the charger does the enlarging once. At factor 2 the cache takes about 1.4 GB.

## To be checked on the device

| Check | State |
|---|---|
| Start through Steam and directly | UNVERIFIED |
| Import with buttons and touch screen | UNVERIFIED |
| Buttons, sticks, trackpads, back buttons, rumble | UNVERIFIED |
| 60 pictures a second at 1280x800, 90 on the OLED model | UNVERIFIED |
| Readable display and launcher | UNVERIFIED |
| Sleep and wake | UNVERIFIED |
| Sound after sleep and after changing headphones | UNVERIFIED |
| Monitor on the dock, connected and removed | UNVERIFIED |
| Game on the SD card | UNVERIFIED |
| Power in milliwatts, Classic and `deck` | UNVERIFIED |
| `modify_ldt` allowed in the Steam runtime | UNVERIFIED |
