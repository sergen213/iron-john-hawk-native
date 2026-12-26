#!/usr/bin/env bash
# Tests with the user's own copy of the game: game_test.sh IJH_NATIVE CASE [ARGUMENT]
#
#   scene LEVEL          every picture that was captured equals the program's own, pixel for pixel
#   views SCENARIO       with the same input a view of 32:9 changes no step of the game (scripts/reference/scenarios)
#   restarts [N]         loads a saved game N times without leaving; neither memory nor open files grow
#   exits                goes from a level to the next and back
#   soak [SECONDS]       turns, shoots, jumps and opens the inventory in a level all the time, with the same limits (docs/testing.md: 1800)
#   startups [N]         starts and ends the program N times in a row, with the same folders
#   no-audio, no-display, no-memory, full-disk
#   missing              an installation without one of its files says which one it is
#   damaged              files with changed bytes; the program may end, but by itself
#   killed               kill -9 while a level runs and while the game is saved; the next start works
#
# Nothing is shown or heard. Exit status 77: skipped.
set -uo pipefail
native=$1 what=$2 argument=${3:-}
[ -d "${IJH_GAME_DIR:-}" ] || { echo "IJH_GAME_DIR is not set"; exit 77; }
disc=$(realpath "$IJH_GAME_DIR")
here=$(dirname "$(realpath "$0")")
work=$(mktemp -d "${TMPDIR:-/tmp}/ijh-game.XXXXXX")
game=
finish() { [ -z "$game" ] || kill -9 "$game" 2>/dev/null; rm -rf "$work"; }
trap finish EXIT
export HOME=$work XDG_CONFIG_HOME=$work/xdg XDG_DATA_HOME=$work/xdg XDG_CACHE_HOME=$work/xdg XDG_STATE_HOME=$work/xdg SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy
unset DISPLAY WAYLAND_DISPLAY

fail() { echo "FAILED: $*"; [ ! -f "$work/log" ] || { echo "--- end of the log"; tail -25 "$work/log"; }; exit 1; }
script() { printf '%s\n' "$@" > "$work/script"; }
# run ARGUMENTS...: the log goes to $work/log. Ten minutes are for a hang only.
limit=600
run() { timeout -k 10 $limit "$native" --headless --game-dir "${installation:-$disc}" --config-dir "$work/config" --data-dir "$work/data" --script "$work/script" --output "$work/out" "$@" > "$work/log" 2>&1; }
has() { grep -aqE "$1" "$work/log" || fail "the log does not have: $1"; }
play=('level' 'steps 20' 'hold Up' 'steps 25' 'let Up' 'key "Left Ctrl" 150' 'steps 15' 'mark played' 'quit')
# The program sees a key only when it looks, and acts when the key is let go. A second is enough on a busy machine as well.
inventory=('key Escape 1000' 'screen inventory 60000' 'wait 1000')
load=("${inventory[@]}" 'key L 1000' 'screen dialog 60000' 'wait 1000' 'key Return 500' 'wait 500' 'level') # the first saved game
save=("${inventory[@]}" 'key S 1000' 'screen dialog 60000' 'wait 1000' 'key Return 500' 'wait 500' 'key Return 500') # under the name that is offered
farm() { rm -rf "$work/farm"; mkdir "$work/farm"; ln -s "$disc"/* "$work/farm/"; installation=$work/farm; }
memory() { awk '/VmRSS/ {print $2}' "/proc/$1/status"; } # KiB
files() { find "/proc/$1/fd" -mindepth 1 2>/dev/null | wc -l; }
threads() { find "/proc/$1/task" -mindepth 1 -maxdepth 1 2>/dev/null | wc -l; }
# watch LAPS MIB ARGUMENTS...: the script writes "lap N" and waits; compares the last lap with the one after a quarter,
# when every cache is warm. MIB: by how much the memory may differ.
watch() {
    local laps=$1 room=$2 warm=$(( $1 / 4 + 1 )) lap pid base= now
    run "${@:3}" & local job=$!
    for ((lap = 1; lap <= laps; ++lap)); do
        until grep -aqs "script: lap $lap " "$work/log"; do kill -0 $job 2>/dev/null || fail "ended before lap $lap"; sleep 0.05; done
        pid=$(pgrep -P "$(pgrep -P $job -x timeout || echo $job)" | head -1)
        now="$(memory "$pid") $(files "$pid") $(threads "$pid")"
        echo "lap $lap: memory KiB, files, threads: $now"
        [ "$lap" != "$warm" ] || base=$now
    done
    wait $job || fail "exit status $?"
    set -- $base $now
    (( $4 <= $1 + room * 1024 )) || fail "memory grew from $1 to $4 KiB"
    (( $5 <= $2 + 2 )) || fail "open files grew from $2 to $5"
    (( $6 <= $3 + 2 )) || fail "threads grew from $3 to $6"
}

case $what in
scene) # he turns, shoots and jumps where he stands; a walk forward ends in a pit in some levels
    script 'level' 'steps 15' 'hold Left' 'steps 10' 'let Left' 'key "Left Ctrl" 150' 'steps 15' 'key Space 150' 'steps 25' 'mark played' 'quit'
    run --level "$argument" --check-scene || fail "exit status $?"
    has 'script: played'; has 'scene check: ([0-9]+) of \1 pictures exact'
    grep -a 'scene check' "$work/log" ;;
views)
    python3 "$here/../../scripts/reference/recording.py" "$argument" "$work/input.rec" || exit 77
    script 'steps 200' 'quit'
    for aspect in original 32:9; do
        run --level 101 --replay "$work/input.rec" --aspect "$aspect" --state-log "$work/$aspect" || fail "$aspect: exit status $?"
        [ "$(wc -l < "$work/$aspect")" -ge 200 ] || fail "$aspect: not enough steps"
    done
    cmp <(head -200 "$work/original") <(head -200 "$work/32:9") || { diff <(head -200 "$work/original") <(head -200 "$work/32:9") | head -4; fail "the views differ"; } ;;
restarts)
    laps=${argument:-12} lines=('level')
    for ((n = 1; n <= laps; ++n)); do lines+=('steps 6' "${load[@]}" 'steps 6' "mark lap $n" 'wait 500'); done
    script "${lines[@]}" 'quit'
    watch "$laps" 4 --level 302 --log-level debug
    [ "$(grep -ac 'loaded [0-9]* bytes in' "$work/log")" -gt "$laps" ] || fail "not every lap loaded a level" ;;
exits)
    leave=('wait 30' 'place 2297.5 999 2 0' 'hold Up' 'wait 1200' 'let Up' 'wait 5000' 'screen level 60000' 'steps 10')
    back=('wait 30' 'place 1526 1359 2 0' "${leave[@]:2}")
    script 'level' 'steps 12' "${leave[@]}" "${back[@]}" 'mark played' 'quit'
    run --level 103 --state-log "$work/states" || fail "exit status $?"
    has 'script: played'
    way=$(awk '$3 != last {printf "%s ", $3; last = $3}' "$work/states")
    [ "$way" = '103 104 103 ' ] || fail "the way was $way" ;;
soak)
    limit=$(( ${argument:-60} * 4 + 600 )) laps=$(( ${argument:-60} / 10 )) lines=('level')
    for ((n = 1; n <= laps; ++n)); do # a lap has 144 steps, ten seconds of the game
        [ $((n % 2)) != 1 ] || lines+=("${load[@]}") # a healthy hero again: his death would end the program
        lines+=('hold Left' 'steps 12' 'let Left' 'key "Left Ctrl" 150' 'steps 24' 'key Space 150' 'steps 30' 'hold Right' 'steps 12' 'let Right'
                "${inventory[@]}" 'key Escape 1000' 'screen level 60000' 'steps 5' 'key H 1000' 'wait 800' 'key H 1000' 'steps 35' "mark lap $n")
    done
    script "${lines[@]}" 'wait 500' 'quit'
    watch "$laps" 16 --level 302 ;;
startups)
    script 'level' 'steps 3' 'mark played' 'quit'
    for ((n = 1; n <= ${argument:-8}; ++n)); do run --level $((n % 2 ? 302 : 101)) || fail "start $n: exit status $?"; has 'script: played'; done ;;
no-audio)
    script "${play[@]}"
    SDL_AUDIODRIVER=nonesuch run --level 302 || fail "exit status $?"
    has 'no sound'; has 'script: played' ;;
no-display) # only drivers that need a desktop; another one could take the real screen
    SDL_VIDEODRIVER=x11,wayland timeout -k 10 300 "$native" --game-dir "$disc" --config-dir "$work/config" --data-dir "$work/data" > "$work/log" 2>&1
    [ $? = 1 ] || fail "exit status $?"
    has 'The window could not be opened' ;;
no-memory)
    command -v prlimit > /dev/null || exit 77
    script "${play[@]}"
    prlimit --as=1500000000 "$native" --headless --game-dir "$disc" --config-dir "$work/config" --data-dir "$work/data" --level 302 > "$work/log" 2>&1
    [ $? = 1 ] || fail "exit status $?"
    has 'memory below 4 GiB' ;;
full-disk) # a tiny file system of its own, in a user namespace
    unshare -Urm true 2>/dev/null || { echo "no user namespaces"; exit 77; }
    mkdir "$work/data" "$work/small"
    script 'level' 'steps 10' "${save[@]}" 'wait 1500' 'level' 'mark played' 'quit'
    export -f run; export native disc work limit
    unshare -Urm bash -c 'mount -t tmpfs -o size=256k tmpfs "$work/small" && run --save-dir "$work/small" --level 302; s=$?; find "$work/small" -name "*.SAV" > "$work/left"; exit $s' || fail "exit status $?"
    has 'could not be saved: No space left'; has 'script: played'
    [ ! -s "$work/left" ] || fail "half a saved game was left: $(cat "$work/left")" ;;
missing)
    script "${play[@]}"
    for file in SCRIPT.GOB OBJECTS.GOB MISC.GOB PROG.FNT levels sound; do
        farm; find "$work/farm/" -maxdepth 1 -iname "$file" -delete
        run --level 302 && fail "it runs without $file"
        [ "$file" != levels ] || file='LEVEL\.TXT'
        has "$file"
    done
    farm; rm -f "$work/farm/music" "$work/farm/VIDEOS" "$work/farm/SAVE" # a copy without them can be played, and without the original program
    find "$work/farm/" -maxdepth 1 \( -iname '*.exe' -o -iname '*.dll' \) -delete
    run --level 302 || fail "exit status $?"
    has 'script: played' ;;
damaged)
    script "${play[@]}"
    for n in 1 2 3 4 5 6 7 8; do
        farm
        for file in SCRIPT.GOB Objects.gob MISC.GOB; do [ $((n % 4)) = 0 ] || [ $((n % 4)) = "$(case $file in S*) echo 1 ;; O*) echo 2 ;; *) echo 3 ;; esac)" ] || continue
            rm "$work/farm/$file"; cp "$disc/$file" "$work/farm/$file"; chmod u+w "$work/farm/$file"
            python3 - "$work/farm/$file" "$n" <<'E' || fail "python3"
import random, sys
r = random.Random(int(sys.argv[2]))
with open(sys.argv[1], "r+b") as f:
    size = f.seek(0, 2)
    if int(sys.argv[2]) > 6: f.truncate(size * 2 // 3); size = size * 2 // 3
    for _ in range(40): f.seek(r.randrange(size)); f.write(bytes([r.randrange(256)]))
E
        done
        run --level 302; status=$?
        echo "round $n: exit status $status, $(grep -aoE 'script: played|message box: .*|guest process fault: signal [0-9]+|scr.*error.*' "$work/log" | head -1)"
        [ $status -le 1 ] || fail "round $n: exit status $status"
    done ;;
killed)
    saving=('level' 'steps 10' "${save[@]::${#save[@]}-1}" 'mark saving' 'key Return 500' 'level' 'mark saved' 'quit')
    script "${saving[@]}"
    run --level 302 || fail "exit status $?"
    [ -s "$work/data/saves/SAVE/00000/SAVE.SAV" ] || fail "nothing was saved"
    cp -r "$work/data/saves" "$work/good"
    for ((n = 0; n < 8; ++n)); do
        rm -f "$work/log"
        setsid "$native" --headless --game-dir "$disc" --config-dir "$work/config" --data-dir "$work/data" --script "$work/script" --output "$work/out" --level 302 > "$work/log" 2>&1 & game=$!
        if ((n)); then until grep -aqs 'script: saving' "$work/log"; do kill -0 $game 2>/dev/null || fail "ended before saving"; sleep 0.01; done; sleep "0.$((n * 5 % 40 / 10))$((n * 5 % 10))"
        else sleep 2; fi
        kill -9 $game; wait $game 2>/dev/null; game=
        script 'level' 'steps 5' 'mark played' 'quit'
        run --load 0 || fail "after kill $n: exit status $?"
        has 'script: played'
        [ -z "$(find "$work/data/saves" -name '*.tmp' -o -name .saving -o -name .staging-game)" ] || fail "leftovers: $(find "$work/data/saves")"
        script "${saving[@]}"
    done ;;
*) echo "unknown case $what"; exit 2 ;;
esac
echo "passed"
