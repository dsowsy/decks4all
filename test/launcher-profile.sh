#!/usr/bin/env bash
# Rootless smoke test of the actual PortMaster launcher; no SDL or handheld needed.
set -euo pipefail

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
launcher="$repo/port/decks4all.sh"
bash -n "$launcher"

tmp=$(mktemp -d "${TMPDIR:-/tmp}/decks4all-profile.XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
tmp=$(cd -- "$tmp" && pwd -P)
mkdir -p "$tmp/home" "$tmp/xdg/PortMaster"

# Limit the real launcher's discovery to our XDG install even if this host
# has a system PortMaster. Guard source separately so a changed search path
# cannot accidentally load a real installation. Skip the memory watcher:
# this smoke test doesn't need its 15 s polling process.
cat > "$tmp/bash-env" <<'EOF'
function [ {
    case "${1-}:${2-}" in
        -d:/opt/system/Tools/PortMaster/|-d:/opt/tools/PortMaster/) return 1 ;;
    esac
    builtin [ "$@"
}
source() {
    case "${1-}" in
        "$XDG_DATA_HOME"/PortMaster/*) builtin source "$@" ;;
        *) printf 'unexpected launcher source: %s\n' "${1-}" >&2; exit 97 ;;
    esac
}
kill() {
    if [[ ${1-} == -0 ]]; then return 1; fi
    builtin kill "$@"
}
EOF

cat > "$tmp/xdg/PortMaster/control.txt" <<'EOF'
CFW_NAME=knulli
CFW_VERSION=fixture
DEVICE_NAME=$TEST_DEVICE
DEVICE_ARCH=aarch64
DISPLAY_WIDTH=640
DISPLAY_HEIGHT=480
directory=${TEST_DIR#/}
ESUDO=
GPTOKEYB2=:
get_controls() {
    DEVICE_BTN_SOUTH=6
    sdl_controllerconfig=mock-sdl-controller-db
}
pm_platform_helper() { :; }
pm_finish() { printf 'ok\n' > "$TEST_DIR/finished"; }
EOF

# The fake aarch64 payload is a host shell script. Check what it actually
# inherits, not merely the launcher's printed defaults.
cat > "$tmp/fake-target" <<'EOF'
#!/bin/sh
set -eu
printf 'layout=%s\npad=%s\nsouth=%s\nsdl=%s\nmusic=%s\ndata=%s\ncwd=%s\n' \
    "${OD2_STICK_LAYOUT-unset}" "${OD2_PAD-unset}" "${OD2_BTN_SOUTH-unset}" \
    "${SDL_GAMECONTROLLERCONFIG-unset}" "${OD2_MUSIC-unset}" "${OD2_DATA-unset}" \
    "$PWD" > "$TEST_DIR/actual"
EOF

run_case() {
    local name=$1 device=$2 want_layout=$3 want_pad=$4 conf=$5
    shift 5
    local work="$tmp/$name" game="$tmp/$name/ports/decks4all"
    mkdir -p "$game"
    cp -- "$tmp/fake-target" "$game/decks4all.aarch64"
    if [[ -n $conf ]]; then printf '%s\n' "$conf" > "$game/pad.conf"; fi
    printf 'layout=%s\npad=%s\nsouth=6\nsdl=mock-sdl-controller-db\nmusic=%s\ndata=%s\ncwd=%s\n' \
        "$want_layout" "$want_pad" "$work/music" "$game/data" "$game" > "$work/expected"
    if ! env -i PATH="$PATH" HOME="$tmp/home" XDG_DATA_HOME="$tmp/xdg" \
        BASH_ENV="$tmp/bash-env" TEST_DIR="$work" TEST_DEVICE="$device" \
        "$@" "$BASH" "$launcher" > "$work/console" 2>&1 ||
        [[ ! -f $work/finished || ! -d $game/data ]] ||
        ! diff -u "$work/expected" "$work/actual"; then
        printf 'FAIL: %s\n' "$name" >&2
        cat -- "$work/console" >&2
        exit 1
    fi
    printf 'ok: %s\n' "$name"
}

# PortMaster test fixture names and panel:
# https://github.com/PortsMaster/PortMaster-GUI/blob/3269b85e59f31cda7ad595c2ec3ba373b411a221/tools/test_suite/data/device_info.json#L465-L610
run_case rg40xx-v-default rg40xx-v single gc ""
run_case rg40xx-h-unmatched rg40xx-h unset unset ""
run_case environment-override rg40xx-v dual native "" OD2_STICK_LAYOUT=dual OD2_PAD=native
run_case pad-conf-override rg40xx-v dual native $'OD2_STICK_LAYOUT=dual\nOD2_PAD=native' \
    OD2_STICK_LAYOUT=single OD2_PAD=gc
