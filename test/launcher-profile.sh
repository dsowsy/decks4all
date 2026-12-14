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

# Isolate discovery from host PortMaster installs. For the Scarab fallback
# case, map the firmware's fixed path to our fixture. Skip the memory watcher.
cat > "$tmp/bash-env" <<'EOF'
function [ {
    case "${2-}" in
        /userdata/system/.local/share/PortMaster/control.txt)
            [[ ${TEST_PM:-} == scarab ]] ;;
        /opt/*|/PortMaster/*|/roms/ports/PortMaster/*|/userdata/*) return 1 ;;
        *) builtin [ "$@" ;;
    esac
}
source() {
    case "${1-}" in
        "$XDG_DATA_HOME"/PortMaster/*|"$TEST_DIR"/ports/PortMaster/*) builtin source "$@" ;;
        /userdata/system/.local/share/PortMaster/control.txt)
            [[ ${TEST_PM:-} == scarab ]] || exit 97
            builtin source "$TEST_PM_FIXTURE" ;;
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
# Simulate a stale ROM root that points at a different storage device.
directory=${HOME#/}/other-rom-root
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
if [ "${TEST_APP_EXIT:-0}" != 0 ]; then
    printf 'fixture application error\n' >&2
    exit "$TEST_APP_EXIT"
fi
EOF

invoke() {
    local work=$1 device=$2
    shift 2
    # Capture through a pipe so the result includes tee's final writes.
    (cd -- "$tmp/home" && env -i PATH="$PATH" HOME="$tmp/home" XDG_DATA_HOME="$tmp/xdg" \
        BASH_ENV="$tmp/bash-env" TEST_DIR="$work" TEST_DEVICE="$device" \
        TEST_PM_FIXTURE="$tmp/xdg/PortMaster/control.txt" \
        "$@" "$BASH" "$work/ports/decks4all.sh") 2>&1
}

run_case() {
    local name=$1 device=$2 want_layout=$3 want_pad=$4 conf=$5
    shift 5
    local work="$tmp/$name" game="$tmp/$name/ports/decks4all" output
    mkdir -p "$game"
    cp -- "$launcher" "$work/ports/decks4all.sh"
    cp -- "$tmp/fake-target" "$game/decks4all.aarch64"
    if [[ -n $conf ]]; then printf '%s\n' "$conf" > "$game/pad.conf"; fi
    printf 'layout=%s\npad=%s\nsouth=6\nsdl=mock-sdl-controller-db\nmusic=%s\ndata=%s\ncwd=%s\n' \
        "$want_layout" "$want_pad" "$work/music" "$game/data" "$game" > "$work/expected"
    if ! output=$(invoke "$work" "$device" "$@") ||
        [[ ! -f $work/finished || ! -d $game/data ]] ||
        ! diff -u "$work/expected" "$work/actual" ||
        ! grep -q -F '[launcher] exit 0' "$game/log.txt"; then
        printf 'FAIL: %s\n' "$name" >&2
        printf '%s\n' "$output" >&2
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
run_case 'Scarab without XDG path' rg40xx-v single gc "" XDG_DATA_HOME="$tmp/unused" TEST_PM=scarab

work="$tmp/startup-failures"
game="$work/ports/decks4all"
mkdir -p "$work/ports"
cp -- "$launcher" "$work/ports/decks4all.sh"
status=0
output=$(invoke "$work" rg40xx-v) || status=$?
[[ $status == 1 && $output == *'Missing app folder beside the launcher'* ]]
printf 'ok: missing app folder reported to console\n'

mkdir -p "$game"
status=0
output=$(invoke "$work" rg40xx-v XDG_DATA_HOME="$tmp/unused") || status=$?
[[ $status == 1 && $output == *'PortMaster control.txt not found'* ]]
grep -q -F 'PortMaster control.txt not found' "$game/log.txt"
printf 'ok: missing PortMaster reported before launching app\n'

status=0
output=$(invoke "$work" rg40xx-v) || status=$?
[[ $status == 1 && $output == *'Missing '*decks4all.aarch64* ]]
grep -q -F "Missing $game/decks4all.aarch64" "$game/log.txt"
printf 'ok: missing binary reported before launching app\n'

cp -- "$tmp/fake-target" "$game/decks4all.aarch64"
status=0
output=$(invoke "$work" rg40xx-v TEST_APP_EXIT=42) || status=$?
[[ $status == 42 && $output == *'fixture application error'* && -f $work/finished ]]
grep -q -F 'fixture application error' "$game/log.txt"
grep -q -F '[launcher] exit 42' "$game/log.txt"
printf 'ok: application stderr and exit status logged; cleanup ran\n'

work="$tmp/unwritable-log"
game="$work/ports/decks4all"
mkdir -p "$game/log.txt"
cp -- "$launcher" "$work/ports/decks4all.sh"
cp -- "$tmp/fake-target" "$game/decks4all.aarch64"
output=$(invoke "$work" rg40xx-v)
[[ $output == *'continuing on the console'* && $output == *'[launcher] exit 0'* ]]
printf 'ok: console diagnostics and launch still work when log cannot be opened\n'
