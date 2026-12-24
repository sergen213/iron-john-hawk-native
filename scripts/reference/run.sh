#!/bin/bash
# Runs the original game (USA disc) under Wine in a private, invisible session. Development reference only.
#
#   scripts/reference/run.sh setup                    creates the game folder and the Wine prefix, starts nothing
#   scripts/reference/run.sh play <path>... [options] replays click paths from scripts/reference/paths
#   scripts/reference/run.sh repl [options]           one JSON step per line on stdin, to find coordinates
#   scripts/reference/run.sh exec <command>...        any command inside the sandbox
#
#   IJH_REF_KEEP=1        keep settings and saves of earlier runs
#   IJH_REF_SCREEN=WxH    resolution of the game and size of its screen (default 800x600)
#   IJH_REF_NAME=NAME     another working copy and prefix (.local/Reference/NAME), for a parallel run
#   IJH_REF_NO_AUDIO=1    run without a sound device
#
# The sandbox (bwrap) has no network and does not show the home directory. It sees the project's scripts read-only and
# .local/Reference writable. The game gets an X screen of its own (rootful Xwayland inside scripts/headless.sh), because
# XTEST clicks and reading the root window do not work in a rootless one. Sound ends in a null sink.
set -euo pipefail
here=$(dirname "$(realpath "${BASH_SOURCE[0]}")")
root=$(realpath "$here/../..")
base=$root/.local/Reference
name=${IJH_REF_NAME:-}
export IJH_REF_GAME=$base/${name:+$name/}game
export IJH_REF_OUT=$base/captures
export WINEPREFIX=$base/${name:+$name/}prefix
export IJH_REF_SCREEN=${IJH_REF_SCREEN:-800x600}
program_hash=59688f445ef3

[ $# -gt 0 ] || { sed -n '2,/^set /{/^set /d;s/^# \{0,1\}//;p}' "$0" >&2; exit 2; }
command -v wine >/dev/null || { echo "reference: wine is not installed" >&2; exit 77; }
command -v bwrap >/dev/null || { echo "reference: bwrap is not installed" >&2; exit 77; }

create_game() {     # the layout the disc's installer makes for the full installation
    local cab=$root/.local/extracted/inst-USA disc=$root/.local/extracted/USA new=$IJH_REF_GAME.new
    [ -d "$cab" ] && [ -d "$disc/media" ] || { echo "reference: the unpacked USA disc is missing" >&2; exit 77; }
    rm -rf "$new"
    mkdir -p "$new"/{Logos,level,MPlevel,save}
    cp --reflink=auto "$cab"/Program_Executable_Files/* "$cab"/Program_DLLs/* "$cab"/Help_files/* \
        "$cab"/Ini_files_Full/* "$disc"/media/* "$new"/
    cp --reflink=auto "$cab"/Data_files/ijh.x13 "$new"/IronJohn.x13
    cp --reflink=auto "$cab"/Data_files/resource.x13 "$new"/
    cp --reflink=auto "$cab"/logos/* "$new"/Logos/
    cp --reflink=auto "$cab"/levels/* "$new"/level/
    cp --reflink=auto "$cab"/MPlevels/* "$new"/MPlevel/
    chmod -R u+w "$new"
    mv "$new" "$IJH_REF_GAME"
}

if [ -z "${IJH_REF_INNER:-}" ]; then
    mkdir -p "$base/captures" "$WINEPREFIX"
    exec 8>"$WINEPREFIX.lock"
    flock -w 900 8 || { echo "reference: the prefix is in use" >&2; exit 1; }
    [ -d "$IJH_REF_GAME" ] || create_game
    [[ $(sha256sum "$IJH_REF_GAME/ijwin.exe") == "$program_hash"* ]] ||
        { echo "reference: ijwin.exe is not the program of the USA disc" >&2; exit 1; }
    export IJH_REF_INNER=session
    "$root/scripts/headless.sh" --size 1920x1440 -- "$0" "$@"
    exit
fi

if [ "$IJH_REF_INNER" = session ]; then
    [ -n "${IJH_HEADLESS_ID:-}" ] && [ "$IJH_HEADLESS_ID" != offscreen ] || { echo "reference: no private session" >&2; exit 77; }
    devices=()
    for node in /dev/dri /dev/nvidia*; do [ -e "$node" ] && devices+=(--dev-bind "$node" "$node"); done
    export IJH_REF_INNER=sandbox
    exec bwrap --unshare-all --die-with-parent --cap-drop ALL \
        --ro-bind /usr /usr --ro-bind /etc /etc --ro-bind /sys /sys --ro-bind-try /opt /opt \
        --symlink usr/bin /bin --symlink usr/bin /sbin --symlink usr/lib /lib --symlink usr/lib /lib64 \
        --proc /proc --dev /dev "${devices[@]}" --tmpfs /tmp --dir /tmp/home \
        --bind "$XDG_RUNTIME_DIR" "$XDG_RUNTIME_DIR" --ro-bind "$root/scripts" "$root/scripts" --bind "$base" "$base" \
        --setenv HOME /tmp/home --unsetenv XDG_CONFIG_HOME --unsetenv XDG_DATA_HOME --unsetenv XDG_CACHE_HOME \
        --unsetenv XDG_STATE_HOME --unsetenv DISPLAY --unsetenv DBUS_SESSION_BUS_ADDRESS --unsetenv XAUTHORITY \
        --chdir "$base" "$here/run.sh" "$@"
fi

export WINEDLLOVERRIDES="winemenubuilder.exe=d;mscoree=d;mshtml=d"

mkdir -p -m 1777 /tmp/.X11-unix
Xwayland -displayfd 6 -geometry "$IJH_REF_SCREEN" -ac -noreset 6>/tmp/display 2>/tmp/xwayland.log &
for _ in {1..400}; do [ -s /tmp/display ] && break; sleep 0.05; done
[ -s /tmp/display ] || { cat /tmp/xwayland.log >&2; echo "reference: no X server" >&2; exit 77; }
DISPLAY=:$(tr -d '\n' < /tmp/display)
export DISPLAY
unset WAYLAND_DISPLAY

# A private PipeWire whose only device is a null sink. The policy profile keeps WirePlumber off real hardware.
if [ -z "${IJH_REF_NO_AUDIO:-}" ] && command -v pipewire-pulse >/dev/null; then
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

# Every run starts like the first one, without settings, profiles or saves (the folder is a working copy).
# The settings belong in the Windows folder: the game names the file without a path. In its own folder it has no effect.
settings=$WINEPREFIX/drive_c/windows/XIIIIronJohn.ini
if [ -z "${IJH_REF_KEEP:-}" ]; then
    rm -rf "${IJH_REF_GAME:?}"/{save,Profiles}
    mkdir "$IJH_REF_GAME/save"
    cp "$IJH_REF_GAME/XIIIIronJohn.ini" "$settings"
fi
sed -i "s/^ScreenWidth=[0-9]*/ScreenWidth=${IJH_REF_SCREEN%x*}/;s/^ScreenHeight=[0-9]*/ScreenHeight=${IJH_REF_SCREEN#*x}/" "$settings"

status=0
case $1 in
    setup) ;;
    exec) shift; "$@" || status=$? ;;
    *) python3 "$here/ijhref.py" "$@" || status=$? ;;
esac
WINEDEBUG=-all wineserver -k 2>/dev/null || true
exit "$status"
