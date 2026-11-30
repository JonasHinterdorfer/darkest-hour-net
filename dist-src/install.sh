#!/bin/sh
# Install or remove dhnet in a Darkest Hour folder (Linux/Wine/Lutris).
#   ./install.sh "/path/to/GOG Games/Darkest Hour"            install
#   ./install.sh --uninstall "/path/to/GOG Games/Darkest Hour" remove
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
SUPPORTED="7a1ae8bb802377b6c9ec808f420ace58475d1816464390422cf97ad450a51eb4"  # GOG 1.05.2 (KVZZ)
UNINSTALL=0; [ "${1:-}" = "--uninstall" ] && { UNINSTALL=1; shift; }
GAME=${1:?usage: install.sh [--uninstall] GAME_DIR}
[ -f "$GAME/Darkest Hour.exe" ] || { echo "No 'Darkest Hour.exe' in $GAME"; exit 1; }
if [ $UNINSTALL = 1 ]; then
  rm -f "$GAME/dhnet.dll" "$GAME/Darkest Hour.exe.manifest"
  echo "Removed dhnet. dhnet.ini and dhnet.log were kept (delete them by hand if you like)."; exit 0
fi
HASH=$(sha256sum "$GAME/Darkest Hour.exe" | cut -d' ' -f1)
if [ "$HASH" != "$SUPPORTED" ]; then
  echo "This Darkest Hour.exe is not the tested GOG 1.05.2 build (sha256 $HASH). Not installing."; exit 1
fi
cp "$HERE/dhnet.dll" "$HERE/Darkest Hour.exe.manifest" "$GAME/"
[ -f "$GAME/dhnet.ini" ] || cp "$HERE/dhnet.ini" "$GAME/"
echo "Installed. Start the game as usual (Lutris, wine, ...)."
