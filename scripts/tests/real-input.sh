#!/bin/bash
# The mouse as a player moves it: motion from the compositor must bring the game's pointer exactly as far as the desktop's
# would go, in a window of any size. It is moved onto QUIT in the main menu and clicked; then the game has to end.
#   scripts/headless.sh --size WxH scripts/tests/real-input.sh BUILD_DIR GAME_DIR W H [options of ijh-native]
# Exit status 0 when it did. Pictures are left in $IJH_SHOTS when it is set.
set -u
build=$1 game=$2 width=$3 height=$4; shift 4
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
program=$(find "$build" -name ijh-native -type f -perm -u+x | head -1)
feeder=$(find "$build" -name ijh-fake-input -type f -perm -u+x | head -1)
[ -x "$program" ] && [ -x "$feeder" ] || { echo "ijh-native or ijh-fake-input is not built in $build"; exit 2; }
cat > "$work/script" <<'S'
screen dialog 60000
wait 2500
window menu.png
mark ready
wait 1500
window moving.png
wait_exit 30
S
mkdir -p "$work/c"; printf "[gameplay]\nskip_intro = true\n" > "$work/c/config.ini"
SDL_AUDIODRIVER=dummy "$program" --game-dir "$game" --config-dir "$work/c" --data-dir "$work/d" --log-level debug --borderless "$@" \
    --script "$work/script" --output "${IJH_SHOTS:-$work/out}" 2> "$work/log" &
pid=$!
for _ in {1..900}; do grep -q "ready" "$work/log" && break; kill -0 $pid 2>/dev/null || break; sleep 0.1; done
python3 - "$width" "$height" <<'P' | "$feeder"
import sys
w, h = map(int, sys.argv[1:])
scale = min(w / 640, h / 400)
scale_y = h / 400                               # the main menu fills the height of the window
x, y = 460 * scale, 367 * scale_y                 # from the left top corner of the page to QUIT
print("rel -9000 -9000\nsleep 100")
steps = 250                                     # two seconds at 125 events a second, as an old mouse
for i in range(steps): print(f"rel {x / steps} {y / steps}\nsleep 8")
print("sleep 300\ndown left\nsleep 120\nup left")
P
wait $pid; status=$?
[ $status = 0 ] || { tail -5 "$work/log"; echo "FAIL: QUIT was not hit (status $status)"; exit 1; }
echo "PASS: ${width}x$height"
