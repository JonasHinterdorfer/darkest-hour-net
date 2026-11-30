#!/bin/sh
# Install or remove dhnet in a Darkest Hour folder (Linux: Lutris, Wine, Proton, ...).
#   ./install.sh GAME_DIR                        multiplayer fix
#   ./install.sh --display 1366x768 GAME_DIR     also: render at 1366x768, scale to full screen
#   ./install.sh --display off GAME_DIR          remove the scaling, restore the old resolution
#   ./install.sh --uninstall GAME_DIR            remove everything
# GAME_DIR is the folder with "Darkest Hour.exe", e.g.
#   ~/Games/gog/darkest-hour-a-hearts-of-iron-game/drive_c/GOG Games/Darkest Hour
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
SUPPORTED="7a1ae8bb802377b6c9ec808f420ace58475d1816464390422cf97ad450a51eb4"  # GOG 1.05.2 (KVZZ)
ACTION=install DISPLAY_RES=
while [ $# -gt 1 ]; do
  case $1 in
    --uninstall) ACTION=uninstall; shift ;;
    --display) DISPLAY_RES=$2; shift 2 ;;
    *) echo "unknown option $1"; exit 2 ;;
  esac
done
GAME=${1:?usage: install.sh [--display WxH|off] [--uninstall] GAME_DIR}
[ -f "$GAME/Darkest Hour.exe" ] || { echo "No 'Darkest Hour.exe' in $GAME"; exit 1; }
CFG="$GAME/settings.cfg"

# Wine only uses a ddraw.dll from the game folder when told to: per-exe override in the prefix.
PREFIX=; case $GAME in */drive_c/*) PREFIX=${GAME%%/drive_c/*} ;; esac
KEY='[Software\\Wine\\AppDefaults\\Darkest Hour.exe\\DllOverrides]'; export KEY
wine_override() {  # on|off
  [ -n "$PREFIX" ] && [ -f "$PREFIX/user.reg" ] || { [ "$1" = on ] && echo "Note: not inside a Wine prefix; set WINEDLLOVERRIDES=ddraw=n,b yourself."; return 0; }
  [ -f "$PREFIX/user.reg.dhnet-bak" ] || cp "$PREFIX/user.reg" "$PREFIX/user.reg.dhnet-bak"
  # drop our section (if any), then append it again when turning on
  awk 'BEGIN{k=ENVIRON["KEY"]} index($0,k)==1{skip=1;next} skip&&/^\[/{skip=0} !skip' "$PREFIX/user.reg" > "$PREFIX/user.reg.tmp"
  if [ "$1" = on ]; then printf '\n%s %s\n"ddraw"="native,builtin"\n' "$KEY" "$(date +%s)" >> "$PREFIX/user.reg.tmp"; fi
  mv "$PREFIX/user.reg.tmp" "$PREFIX/user.reg"
}
# settings.cfg lines 4-7: resolution choice, width, height, display mode
set_cfg() {  # choice width height mode
  awk -v a="$1" -v b="$2" -v c="$3" -v d="$4" 'BEGIN{v[4]=a;v[5]=b;v[6]=c;v[7]=d} (NR in v){sub(/^[^ #]*/, v[NR])} {print}' "$CFG" > "$CFG.tmp" && mv "$CFG.tmp" "$CFG"
}
display_off() {
  rm -f "$GAME/ddraw.dll" "$GAME/ddraw.ini"; wine_override off
  if [ -f "$CFG.dhnet-bak" ]; then
    set_cfg $(sed -n '4,7{s/[ #].*//;p}' "$CFG.dhnet-bak" | tr -d '\r' | tr '\n' ' '); rm -f "$CFG.dhnet-bak"
  fi
}

if [ $ACTION = uninstall ]; then
  rm -f "$GAME/dhnet.dll" "$GAME/Darkest Hour.exe.manifest"; display_off
  echo "Removed dhnet. dhnet.ini and dhnet.log were kept (delete them by hand if you like)."; exit 0
fi
HASH=$(sha256sum "$GAME/Darkest Hour.exe" | cut -d' ' -f1)
[ "$HASH" = "$SUPPORTED" ] || { echo "This Darkest Hour.exe is not the tested GOG 1.05.2 build (sha256 $HASH). Not installing."; exit 1; }
cp "$HERE/dhnet.dll" "$HERE/Darkest Hour.exe.manifest" "$GAME/"
[ -f "$GAME/dhnet.ini" ] || cp "$HERE/dhnet.ini" "$GAME/"
echo "Installed the multiplayer fix."

case $DISPLAY_RES in
  "") ;;
  off) display_off; echo "Display scaling removed, previous resolution restored." ;;
  *x*)
    W=${DISPLAY_RES%x*} H=${DISPLAY_RES#*x}
    [ -f "$CFG.dhnet-bak" ] || cp "$CFG" "$CFG.dhnet-bak"
    cp "$HERE/ddraw.dll" "$GAME/"; [ -f "$GAME/ddraw.ini" ] || cp "$HERE/ddraw.ini" "$GAME/"
    set_cfg 6 "$W" "$H" 0; wine_override on
    echo "Display: game renders at ${W}x${H}, scaled to your screen (settings in ddraw.ini)." ;;
  *) echo "--display needs WxH (e.g. 1366x768) or off"; exit 2 ;;
esac
echo "Start the game as usual (close it first if it is running)."
