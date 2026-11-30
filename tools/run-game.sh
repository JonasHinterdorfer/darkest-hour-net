#!/usr/bin/env bash
# Launch one Darkest Hour instance for testing.
#   tools/run-game.sh [options] NAME
#   -d N        X display number for a private Xvfb (default 90); "real" = use the current desktop
#   -g DIR      game dir (default work/game)
#   -p DIR      wine prefix (default work/prefix/pfx)
#   -s on|off   install the dhnet shim + manifest into the game dir (default on)
#   -m MODE     DHNET_MODE: net|proxy|fail (default net)
#   -t CHANNELS extra WINEDEBUG channels (default: +loaddll)
#   -r WxH      Xvfb screen size (default 1920x1080)
# Logs go to logs/NAME/: wine.log, dhnet.log, xvfb.log. Prints the PID of wine.
set -euo pipefail
PROJ=$(cd "$(dirname "$0")/.." && pwd)
DISP=90 GAME=$PROJ/work/game PREFIX=$PROJ/work/prefix-sys SHIM=on MODE=${DHNET_MODE:-net} TRACE=+loaddll RES=1920x1080
while getopts d:g:p:s:m:t:r: o; do case $o in
  d) DISP=$OPTARG;; g) GAME=$(realpath "$OPTARG");; p) PREFIX=$(realpath "$OPTARG");;
  s) SHIM=$OPTARG;; m) MODE=$OPTARG;; t) TRACE=$OPTARG;; r) RES=$OPTARG;;
  *) sed -n '2,12p' "$0"; exit 2;; esac; done
shift $((OPTIND-1)); NAME=${1:?instance name}
LOG=$PROJ/logs/$NAME; mkdir -p "$LOG"

WINE=${WINE:-/usr/bin/wine}   # system wine by default; WINE=<proton>/files/bin/wine needs the steam runtime

if [[ $SHIM == on ]]; then
  if command -v i686-w64-mingw32-gcc >/dev/null; then make -s -C "$PROJ/shim"; fi
  cp "$PROJ/build/dhnet.dll" "$GAME/dhnet.dll"
  cp "$PROJ/shim/Darkest Hour.exe.manifest" "$GAME/"
else
  rm -f "$GAME/dhnet.dll" "$GAME/Darkest Hour.exe.manifest"
fi

if [[ $DISP != real ]]; then
  if [[ ! -e /tmp/.X11-unix/X$DISP ]]; then
    setsid Xvfb ":$DISP" -screen 0 "${RES}x${DEPTH:-16}" -nolisten tcp >"$LOG/xvfb.log" 2>&1 &
    sleep 1
  fi
  export DISPLAY=:$DISP
  unset WAYLAND_DISPLAY
fi

export WINEPREFIX=$PREFIX
export WINEDEBUG=${TRACE}
export DHNET_LOG="Z:${LOG//\//\\}\\dhnet.log"
export DHNET_MODE=$MODE
export WINEDLLOVERRIDES="mscoree,mshtml=${WINEDLLOVERRIDES:+;$WINEDLLOVERRIDES}"   # no mono/gecko prompts
: >"$LOG/dhnet.log"
cd "$GAME"
setsid "$WINE" "Darkest Hour.exe" >"$LOG/wine.log" 2>&1 &
echo $!
