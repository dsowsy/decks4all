#!/bin/bash
# PORTMASTER: decks4all.zip, decks4all.sh
# Resolve the installation from the script being launched. PortMaster's
# $directory need not name the active KNULLI share, particularly on a 2nd SD.
PORTSDIR=$(CDPATH= cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P) || exit 1
ROMDIR=$(dirname -- "$PORTSDIR")
GAMEDIR="$PORTSDIR/decks4all"
if ! cd -- "$GAMEDIR"; then
    echo "[launcher] Missing app folder beside the launcher: $GAMEDIR" >&2
    exit 1
fi
# Log before loading PortMaster; mirror errors into EmulationStation's logs.
if : > "$GAMEDIR/log.txt"; then
    exec > >(tee -a "$GAMEDIR/log.txt") 2>&1
else
    echo "[launcher] Cannot write $GAMEDIR/log.txt; continuing on the console" >&2
fi
echo "== decks4all launcher == $(date)  uptime $(cut -d. -f1 /proc/uptime)s"
echo "[launcher] app folder: $GAMEDIR"

XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}
controlfolder=
for candidate in "/opt/system/Tools/PortMaster" "/opt/tools/PortMaster" \
    "$XDG_DATA_HOME/PortMaster" "/userdata/system/.local/share/PortMaster" \
    "/PortMaster" "$PORTSDIR/PortMaster" "/roms/ports/PortMaster"; do
    if [ -r "$candidate/control.txt" ]; then
        controlfolder=$candidate
        break
    fi
done
if [ -z "$controlfolder" ]; then
    echo "[launcher] PortMaster control.txt not found. On KNULLI: Start > Device Settings > Install PortMaster." >&2
    exit 1
fi
echo "[launcher] PortMaster: $controlfolder/control.txt"
if ! source "$controlfolder/control.txt" || ! declare -F get_controls >/dev/null; then
    echo "[launcher] Could not initialize PortMaster (control.txt)" >&2
    exit 1
fi
[ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"
get_controls || echo "[launcher] PortMaster controller setup failed; continuing" >&2
echo "CFW=${CFW_NAME} ${CFW_VERSION} device=${DEVICE_NAME} panel=${DISPLAY_WIDTH}x${DISPLAY_HEIGHT}"
if [ -z "$DEVICE_ARCH" ]; then
    echo "[launcher] PortMaster did not detect a device architecture" >&2
    exit 1
fi
BINARY="decks4all.${DEVICE_ARCH}"
if [ ! -f "$GAMEDIR/$BINARY" ]; then
    echo "[launcher] Missing $GAMEDIR/$BINARY (PortMaster detected $DEVICE_ARCH)" >&2
    exit 1
fi
if command -v getconf >/dev/null; then
    echo "[launcher] runtime: $(getconf GNU_LIBC_VERSION 2>/dev/null || echo unknown)"
fi

# Match the model, not the panel: the RG40XX H has two sticks at 640x480.
case "${DEVICE_NAME,,}" in
  rg40xx-v|rg40xxv|'rg40xx v'|'anbernic rg40xx v'|'anbernic rg40xx-v'|'anbernic rg40xxv')
    export OD2_STICK_LAYOUT="${OD2_STICK_LAYOUT:-single}"
    if [[ "${CFW_NAME,,}" = knulli ]]; then export OD2_PAD="${OD2_PAD:-gc}"; fi
    ;;
esac

# Pad: read the pad natively by PHYSICAL position, using ROCKNIX's own map.
# Labels are Nintendo-style: A = east, B = south, X = north, Y = west.
for p in SOUTH EAST NORTH WEST SELECT START DPAD_UP:UP DPAD_DOWN:DOWN DPAD_LEFT:LEFT DPAD_RIGHT:RIGHT TL:L1 TR:R1 TL2:L2 TR2:R2 THUMBL:L3 THUMBR:R3; do
  src="${p%%:*}"; dst="${p#*:}"
  v="$(eval echo "\${DEVICE_BTN_${src}:-}")"
  [ -n "$v" ] && export "OD2_BTN_${dst}=$v"
done
[ -f "$GAMEDIR/pad.conf" ] && { set -a; . "$GAMEDIR/pad.conf"; set +a; }
echo "input: sticks=${OD2_STICK_LAYOUT:-dual} pad=${OD2_PAD:-auto}"

export OD2_MUSIC="${OD2_MUSIC:-$ROMDIR/music}"
export OD2_DATA="$GAMEDIR/data"
# Coming from the old "OpenDeck 2 Tracks" port: take over its settings,
# mapping and analysis cache (copied once; the old folder is left alone).
OLDDATA="$PORTSDIR/opendeck-2tracks/data"
if [ ! -d "$OD2_DATA" ] && [ -d "$OLDDATA" ]; then
  echo "[launcher] copying settings and analysis from $OLDDATA"
  cp -r "$OLDDATA" "$OD2_DATA"
fi
mkdir -p "$OD2_DATA"
# Keep the mappings supplied by the frontend if PortMaster returned none.
export SDL_GAMECONTROLLERCONFIG="${sdl_controllerconfig:-$SDL_GAMECONTROLLERCONFIG}"
export OD2_LOG_STDERR=1

if [ ! -x "$GAMEDIR/$BINARY" ]; then
    $ESUDO chmod +x "$GAMEDIR/$BINARY" || {
        echo "[launcher] Cannot make $GAMEDIR/$BINARY executable" >&2
        exit 1
    }
fi
# gptokeyb only as the Select+Start kill switch; every key is unassigned.
$GPTOKEYB2 "$BINARY" -c "$GAMEDIR/decks4all.gptk" > /dev/null 2>&1 &
pm_platform_helper "$GAMEDIR/$BINARY"

echo "[launcher] starting $BINARY"
./"$BINARY" &
APP=$!
( while kill -0 $APP 2>/dev/null; do sleep 15
    r=$(awk '/^VmRSS/{print $2}' /proc/$APP/status 2>/dev/null); a=$(awk '/^MemAvailable/{print $2}' /proc/meminfo)
    [ -n "$r" ] && echo "[mem] decks4all RSS $((r/1024)) MB, MemAvailable $((a/1024)) MB"; done ) &
wait $APP
status=$?
echo "[launcher] exit $status"
pm_finish
exit "$status"
