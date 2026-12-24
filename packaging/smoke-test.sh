#!/usr/bin/env bash
# Starts an AppImage in a clean Ubuntu 24.04 that has none of the bundled libraries, only what a desktop provides.
#
# Usage: packaging/smoke-test.sh [options] IMAGE.AppImage
#   --engine podman|docker|bwrap   (default: the first one that is installed)
#   --media PATH    your disc image (.cue, .iso), archive or game folder; repeatable. The test imports each one into an
#                   empty home directory and verifies the installation. With the first one, which must be complete, it
#                   also starts the game without a display, and starts everything again without the media
#   --script FILE   script for the game instead of "take a picture of the menu, start a new game and take a picture of
#                   the first level"; see src/app/script.h
#   --out DIR       where pictures and logs go  (default: build/smoke-test)
#
# Always checked: the programs find their libraries, --version works, --self-test finds no fault (graphics excepted: there
# is no driver), and the launcher or inspector keeps running on Qt's offscreen platform. No window opens and no sound plays.
# bwrap reuses the base image cached by build-in-container.sh. All need network access for the desktop libraries.
set -euo pipefail
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
engine='' media=() script='' out=$root/build/smoke-test image=''
while (($#)); do
    case $1 in
        --engine) engine=${2:?}; shift 2 ;;
        --media) media+=("$(realpath "${2:?}")"); shift 2 ;;
        --script) script=$(realpath "${2:?}"); shift 2 ;;
        --out) out=$(realpath -m "${2:?}"); shift 2 ;;
        -h | --help) sed -n '2,/^set /{/^set /d;s/^# \{0,1\}//;p}' "$0"; exit 0 ;;
        -*) echo "unknown option: $1 (see --help)" >&2; exit 2 ;;
        *) image=$(realpath "$1"); shift ;;
    esac
done
[[ -x $image ]] || { echo "smoke-test: no executable image '$image' (see --help)" >&2; exit 1; }
for path in "${media[@]}"; do [[ -e $path ]] || { echo "smoke-test: $path does not exist" >&2; exit 1; }; done
if [[ -z $engine ]]; then
    for engine in podman docker bwrap none; do command -v "$engine" >/dev/null && break; done
fi
rm -rf "$out"
mkdir -p "$out"
if [[ -n $script ]]; then cp "$script" "$out/script.txt"
else cat >"$out/script.txt" <<'EOF'
wait 2000
key Escape
wait 3000
shot menu.png
key Return
wait 13000
key Space
wait 4000
shot level.png
quit
EOF
fi

mounts=("$image:/image.AppImage")
in_box=()
for path in "${media[@]}"; do # a CUE sheet needs the files beside it, so its directory is mounted
    place=/media/${#in_box[@]}
    if [[ -d $path ]]; then mounts+=("$path:$place"); in_box+=("$place")
    else mounts+=("$(dirname "$path"):$place"); in_box+=("$place/$(basename "$path")"); fi
done

# shellcheck disable=SC2016
inside='
set -eu
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq >/dev/null
apt-get install -y -qq --no-install-recommends libstdc++6 libgl1 libegl1 libopengl0 libx11-6 libx11-xcb1 libxcb1 \
    libwayland-client0 libwayland-cursor0 libwayland-egl1 libfontconfig1 libfreetype6 libdbus-1-3 fonts-dejavu-core \
    >/dev/null 2>&1
unset LD_PRELOAD
export HOME="/tmp/home of a user" QT_QPA_PLATFORM=offscreen SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy LANG=C.UTF-8 APPIMAGE_EXTRACT_AND_RUN=1
mkdir -p "$HOME" && cd /tmp
fail() { echo "FAIL $*"; exit 1; }
ldd --version | head -1
for tool in wine wine64 unshield 7z unrar bsdtar unzip innoextract bchunk; do ! command -v $tool || fail "$tool is not expected here"; done
/image.AppImage --appimage-extract >/dev/null
bin=/tmp/squashfs-root/usr/bin
for program in $bin/* /tmp/squashfs-root/usr/lib/qt6/plugins/*/*.so; do
    case $program in *.conf | *\**) continue ;; esac
    if ldd "$program" | grep "not found"; then fail "$program"; fi
done
echo "PASS all libraries resolve"
/image.AppImage --version
echo "PASS --version"
keeps_running() {
    status=0
    timeout 8 /tmp/squashfs-root/AppRun >/out/window.log 2>&1 || status=$?
    [ $status = 124 ] || { cat /out/window.log; fail "the $1 ended with status $status"; }
    echo "PASS $1 keeps running (offscreen)"
}
if [ -x $bin/ijh-inspector ]; then keeps_running inspector; exit 0; fi
if [ -x $bin/ijh-launcher ]; then keeps_running launcher; else echo "SKIPPED launcher: not in this image"; fi

self_test() { # status 2: something is BLOCKED, for example without an installation
    status=0
    timeout 120 /image.AppImage --headless --self-test >"$1" 2>&1 || status=$?
    [ $status -le 2 ] && grep -q "^PASS  *guest_execution" "$1" || { cat "$1"; fail "self-test, status $status"; }
    if grep "^FAIL" "$1" | grep -v " renderer_"; then fail "self-test"; fi
}
self_test /out/self-test.log
echo "PASS --self-test without an installation; graphics not tested"
if [ $# = 0 ]; then echo "SKIPPED import and game: no --media"; exit 0; fi

import() { # medium log
    status=0
    /image.AppImage --import-media "$1" >"$2" 2>&1 || status=$?
    if [ $status = 9 ]; then # files are missing on the medium itself, as in a stripped-down copy
        grep "NOT complete" "$2"
        echo "PASS reading $(basename "$1"); SKIPPED verification, the medium is not complete"
        return
    fi
    [ $status = 0 ] || { tail -20 "$2"; fail "import of $1, exit status $status"; }
    /image.AppImage --verify-installation >/out/verify.log 2>&1 || { tail -20 /out/verify.log; fail "--verify-installation"; }
    echo "PASS import and verification of $(basename "$1")"
}
first=$1
shift
import "$first" /out/import.log
number=1
for medium; do
    number=$((number + 1))
    (export HOME="/tmp/other home $number"; mkdir -p "$HOME"; import "$medium" "/out/import$number.log"; rm -rf "$HOME")
done
self_test /out/self-test-installed.log
echo "PASS --self-test with the installation; graphics not tested"
again() { # every call is a new process, as after a restart
    /image.AppImage --list-installations >/out/list.log 2>&1 || { cat /out/list.log; fail "--list-installations"; }
    /image.AppImage --verify-installation >/out/verify.log 2>&1 || { tail -20 /out/verify.log; fail "--verify-installation"; }
    /image.AppImage --validate-assets >/out/validate.log 2>&1 || { tail -20 /out/validate.log; fail "--validate-assets"; }
}
again
echo "PASS the installation is listed and verified"
play() { # output directory
    status=0
    timeout 300 /image.AppImage --skip-launcher --headless --script /out/script.txt --output "$1" >"$1.log" 2>&1 || status=$?
    [ $status = 0 ] || { tail -20 "$1.log"; fail "the game ended with status $status"; }
    [ -n "$(find "$1" -name "*.png" -size +20k)" ] || fail "the game showed no picture, or only an empty one"
}
mkdir -p /out/first /out/second
play /out/first
echo "PASS the game shows pictures and ends normally"
again
play /out/second
echo "PASS a second start needs no import"
'
case $engine in
podman | docker)
    volumes=(-v "$out:/out")
    for mount in "${mounts[@]}"; do volumes+=(-v "$mount:ro"); done
    "$engine" run --rm --security-opt label=disable "${volumes[@]}" ubuntu:24.04 bash -c "$inside" smoke-test "${in_box[@]}" ;;
bwrap)
    base=${IJH_TOOLS_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/ijh-native-packaging}/ubuntu-base-24.04.5-base-amd64.tar.gz
    preload=$root/build/container/noble/usr/lib/nochown.so
    [[ -f $base && -f $preload ]] || { echo "smoke-test: run build-in-container.sh --engine bwrap first" >&2; exit 1; }
    clean=$(mktemp -d "$root/build/container/smoke.XXXXXX")
    trap 'rm -rf "$clean"' EXIT
    tar -xzf "$base" -C "$clean" --no-same-owner
    cp "$preload" "$clean/usr/lib/nochown.so"
    echo 'APT::Sandbox::User "root";' >"$clean/etc/apt/apt.conf.d/99single-user"
    mkdir -p "$clean/out" "$clean/media"
    touch "$clean/image.AppImage"
    volumes=(--bind "$out" /out)
    for mount in "${mounts[@]}"; do
        [[ -f ${mount%:/*} ]] || mkdir -p "$clean/${mount##*:/}"
        volumes+=(--ro-bind "${mount%:/*}" "/${mount##*:/}")
    done
    bwrap --unshare-user --unshare-pid --uid 0 --gid 0 --bind "$clean" / --proc /proc --dev /dev --tmpfs /tmp "${volumes[@]}" \
        --clearenv --setenv PATH /usr/sbin:/usr/bin:/sbin:/bin --setenv LD_PRELOAD /usr/lib/nochown.so \
        --ro-bind /etc/resolv.conf /etc/resolv.conf bash -c "$inside" smoke-test "${in_box[@]}" ;;
*) echo "smoke-test: install podman, docker or bubblewrap" >&2; exit 1 ;;
esac
