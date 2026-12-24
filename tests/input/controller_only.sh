#!/bin/bash
# Plays the user's game with a virtual gamepad in a private session: controller_only.sh IJH_NATIVE [FOLDER FOR PICTURES]
# Passes when every screen was reached, the game was saved under its default name and the program ended by itself.
set -u
[ -d "${IJH_GAME_DIR:-}" ] || { echo "IJH_GAME_DIR is not set"; exit 77; }
here=$(dirname "$(realpath "$0")")
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
SDL_AUDIODRIVER=dummy "$here/../../scripts/headless.sh" --size 1280x800 -- "$1" --game-dir "$IJH_GAME_DIR" --config-dir "$work/config" --data-dir "$work/data" \
    --renderer opengl --script "$here/controller_only.txt" --output "${2:-$work/pictures}" || exit
grep -rqa 'Game 2' "$work/data/saves/SAVE/00001" || { echo "the saved game has no default name"; exit 1; }
