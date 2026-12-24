#!/bin/bash
# Runs the original program (disc version) under Wine in a private, invisible session, or ijh-native with the same input.
# Development reference only; see docs/reference-baseline.md.
#
#   scripts/reference/run.sh setup                 creates the Wine prefix with the working copy, starts nothing
#   scripts/reference/run.sh wine SCENARIO...      replays scenarios from scripts/reference/scenarios under Wine
#   scripts/reference/run.sh ours SCENARIO...      the same input in ijh-native (IJH_NATIVE, default build/Reference)
#   scripts/reference/run.sh compare SCENARIO...   both, then the comparison of pictures and game state
#   scripts/reference/run.sh exec COMMAND...       any command inside the sandbox
#
#   IJH_REF_KEEP=1        keep the saved games of the scenario before
#   IJH_REF_NAME=NAME     another prefix with its own copy (.local/Reference/NAME), for parallel runs
#   IJH_REF_TRACE=+ddraw  WINEDEBUG channels; the log goes to wine.log next to the pictures
#   IJH_REF_NO_AUDIO=1    without a sound device; else Wine gets a private sound server whose only output is a null sink
#
# The sandbox (bwrap) has no network and does not show the home directory. It sees the project's scripts and
# .local/game (the disc, D:) read-only, .local/Reference and the prefix writable. The program gets an X screen of its own of 640x400 (rootful Xwayland inside
# scripts/headless.sh), which is exactly its display mode.
set -euo pipefail
here=$(dirname "$(realpath "${BASH_SOURCE[0]}")")
root=$(realpath "$here/../..")
base=$root/.local/Reference
name=${IJH_REF_NAME:-}
export WINEPREFIX=${name:+$base/$name/prefix}
export WINEPREFIX=${WINEPREFIX:-$root/.local/reference-prefix}
export IJH_REF_GAME=$WINEPREFIX/drive_c/IronJohn    # not the root of a drive: the program looks "." up (0x4072ec)
disc=$root/.local/game
export PYTHONDONTWRITEBYTECODE=1
program_hash=6dd5cd80559771e7

[ $# -gt 0 ] || { sed -n '2,/^set /{/^set /d;s/^# \{0,1\}//;p}' "$0" >&2; exit 2; }
case $1 in
    ours) exec python3 "$here/ijhref.py" "$@" ;;
    compare)
        shift
        status=0
        "$0" wine "$@" || status=$?
        "$0" ours "$@" || status=$?
        [ "$status" = 77 ] && exit 77
        exec python3 "$root/scripts/compare-shots.py" "${@/#/$base/captures/}" ;;
    setup | wine | exec) ;;
    *) echo "reference: unknown command $1" >&2; exit 2 ;;
esac
for tool in wine bwrap Xwayland; do
    command -v $tool >/dev/null || { echo "reference: $tool is not installed" >&2; exit 77; }
done

if [ -z "${IJH_REF_INNER:-}" ]; then
    mkdir -p "$base/captures" "$WINEPREFIX"
    exec 8>"$WINEPREFIX.lock"
    flock -w 900 8 || { echo "reference: the prefix is in use" >&2; exit 1; }
    [ -f "$disc/IJWIN.EXE" ] || { echo "reference: .local/game is missing" >&2; exit 77; }
    [[ $(sha256sum "$disc/IJWIN.EXE") == "$program_hash"* ]] ||
        { echo "reference: IJWIN.EXE is not the program of the disc" >&2; exit 1; }
    export IJH_REF_INNER=session
    "$root/scripts/headless.sh" --size 1280x800 -- "$0" "$@" 8>&-
    exit
fi

if [ "$IJH_REF_INNER" = session ]; then
    [ -n "${IJH_HEADLESS_ID:-}" ] && [ "$IJH_HEADLESS_ID" != offscreen ] || { echo "reference: no private session" >&2; exit 77; }
    devices=()  # without them Xwayland crashes in its OpenGL setup
    for node in /dev/dri /dev/nvidia*; do [ -e "$node" ] && devices+=(--dev-bind "$node" "$node"); done
    export IJH_REF_INNER=sandbox
    exec bwrap --unshare-all --die-with-parent --cap-drop ALL \
        --ro-bind /usr /usr --ro-bind /etc /etc --ro-bind /sys /sys --ro-bind-try /opt /opt \
        --symlink usr/bin /bin --symlink usr/bin /sbin --symlink usr/lib /lib --symlink usr/lib /lib64 \
        --proc /proc --dev /dev "${devices[@]}" --tmpfs /tmp --dir /tmp/home \
        --bind "$XDG_RUNTIME_DIR" "$XDG_RUNTIME_DIR" --ro-bind "$root/scripts" "$root/scripts" --ro-bind "$disc" "$disc" \
        --bind "$base" "$base" --bind "$WINEPREFIX" "$WINEPREFIX" \
        --setenv HOME /tmp/home --unsetenv XDG_CONFIG_HOME --unsetenv XDG_DATA_HOME --unsetenv XDG_CACHE_HOME \
        --unsetenv XDG_STATE_HOME --unsetenv DISPLAY --unsetenv DBUS_SESSION_BUS_ADDRESS --unsetenv XAUTHORITY \
        --chdir "$base" "$here/run.sh" "$@"
fi

export WINEDLLOVERRIDES="winemenubuilder.exe=d;mscoree=d;mshtml=d"

mkdir -p -m 1777 /tmp/.X11-unix
Xwayland -displayfd 6 -geometry 640x400 -ac -noreset 6>/tmp/display 2>/tmp/xwayland.log &
for _ in {1..400}; do [ -s /tmp/display ] && break; sleep 0.05; done
[ -s /tmp/display ] || { cat /tmp/xwayland.log >&2; echo "reference: no X server" >&2; exit 77; }
DISPLAY=:$(tr -d '\n' < /tmp/display)
export DISPLAY
unset WAYLAND_DISPLAY

# A private PipeWire whose only device is a null sink. The policy profile keeps WirePlumber off real hardware.
if [ -z "${IJH_REF_NO_AUDIO:-}" ]; then
    pipewire >/tmp/pipewire.log 2>&1 &
    for _ in {1..200}; do [ -S "$XDG_RUNTIME_DIR/pipewire-0" ] && break; sleep 0.05; done
    { wireplumber --profile=policy & pipewire-pulse & } >>/tmp/pipewire.log 2>&1
    # Wine's sound driver hangs for minutes when it meets a server without a sink, so wait for ours.
    ready=
    for _ in {1..200}; do
        pactl list short sinks 2>/dev/null | grep -q ijhref ||
            pactl load-module module-null-sink sink_name=ijhref rate=44100 channels=2 >/dev/null 2>&1 || true
        pactl set-default-sink ijhref 2>/dev/null || true
        [ "$(pactl get-default-sink 2>/dev/null)" = ijhref ] && { ready=1; break; }
        sleep 0.05
    done
    [ -n "$ready" ] || { cat /tmp/pipewire.log >&2; echo "reference: no sound server" >&2; exit 77; }
fi

if [ ! -f "$WINEPREFIX/system.reg" ]; then
    WINEDEBUG=-all wineboot -i >/dev/null 2>&1
    WINEDEBUG=-all wineserver -w
    # Wine links the user folders to the home directory: replace every such link by a plain directory.
    find "$WINEPREFIX/drive_c/users" -maxdepth 2 -type l | while read -r link; do rm "$link"; mkdir "$link"; done
    rm -f "$WINEPREFIX/dosdevices/z:"
    ln -s "$base" "$WINEPREFIX/dosdevices/z:"
fi
ln -sfn "$disc" "$WINEPREFIX/dosdevices/d:"
if [ ! -d "$IJH_REF_GAME" ]; then
    rm -rf "$IJH_REF_GAME.new"
    cp -r --reflink=auto "$disc" "$IJH_REF_GAME.new"
    chmod -R u+w "$IJH_REF_GAME.new"
    mv "$IJH_REF_GAME.new" "$IJH_REF_GAME"
fi

# The program names its settings file without a path, so it belongs in the Windows folder.
printf '[Paths]\r\nCDDPath=D:\\\r\n' > "$WINEPREFIX/drive_c/windows/IronJohn.INI"

status=0
case $1 in
    setup) ;;
    exec) shift; "$@" || status=$? ;;
    *) python3 "$here/ijhref.py" "$@" || status=$? ;;
esac
WINEDEBUG=-all wineserver -k 2>/dev/null || true
exit "$status"
