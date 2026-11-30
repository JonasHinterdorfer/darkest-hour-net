#!/usr/bin/env bash
# Cross-machine test: host here (display :90), client on a remote machine over ssh (its own Xvfb :90).
#   tools/test-remote.sh [REMOTE_SSH_HOST] [RUN_SECONDS]
# The remote needs the project at the same path (~/Projects/Cpp/darkest-hour-net), the game in work/game
# and Nix; it runs in the flake's .#remote devshell (wine from Nix, fresh prefix work/prefix-remote).
# Env: HOST_IP (default: this machine's Tailscale IPv4), DHNET_MODE for both sides (default net).
set -euo pipefail
cd "$(dirname "$0")/.."
REMOTE=${1:?ssh host of the second machine} RUN=${2:-60}
RPROJ='~/Projects/Cpp/darkest-hour-net'
HOST_IP=${HOST_IP:-$(ip -4 -br addr show tailscale0 | awk '{print $3}' | cut -d/ -f1)}
MODE=${DHNET_MODE:-net}
OUT=logs/test-remote-$(date +%Y%m%d-%H%M%S); mkdir -p "$OUT"
NIXP='export PATH=$HOME/.local/state/nix/profile/bin:$PATH'
r() { ssh "$REMOTE" "$NIXP; cd $RPROJ && nix develop .#remote -c bash -c '$1'" 2>/dev/null; }
rc() { r "tools/click.sh 90 $1 $2 ${3:-2}"; }
c() { tools/click.sh "$@"; }
shot() { DISPLAY=:90 magick import -window root "$OUT/$1-host.png"; r "DISPLAY=:90 magick import -window root /tmp/dh-shot.png" && scp -q "$REMOTE:/tmp/dh-shot.png" "$OUT/$1-client.png"; }
cleanup() {
  WINEPREFIX=$PWD/work/prefix-sys wineserver -k 2>/dev/null || true; pkill -x Xvfb || true
  r 'WINEPREFIX=$PWD/work/prefix-remote wineserver -k; pkill -x Xvfb' || true
}
cleanup; sleep 1

# push the current DLL + manifest (the remote has no cross compiler)
make -s -C shim
scp -q build/dhnet.dll "$REMOTE:Projects/Cpp/darkest-hour-net/build/dhnet.dll" 2>/dev/null || { ssh "$REMOTE" "mkdir -p $RPROJ/build"; scp -q build/dhnet.dll "$REMOTE:Projects/Cpp/darkest-hour-net/build/dhnet.dll"; }
rsync -a tools shim "$REMOTE:Projects/Cpp/darkest-hour-net/"

DHNET_MODE=$MODE tools/run-game.sh -d 90 "${OUT#logs/}/host" >/dev/null
r "DHNET_MODE=$MODE tools/run-game.sh -d 90 -p work/prefix-remote client >/dev/null"
sleep 60; shot 01-menu

c 90 964 680 3; c 90 964 640 4; c 90 964 600 8                     # host: Multiplayer > Internet > Host
rc 964 680 3; rc 964 640 4                                          # client: Multiplayer > Internet
r "DISPLAY=:90 xdotool mousemove 962 751 click 1 key End \$(printf \"BackSpace %.0s\" {1..40}) type $HOST_IP"
shot 02-ip; rc 964 640 20                                           # Join
shot 03-lobby
c 90 586 436 20                                                     # scenario 1936
c 90 750 280 3; rc 786 280 4                                        # UK / France
c 90 1384 902 90                                                    # Start (remote loads slower)
shot 04-loaded
for i in 1 2; do c 90 834 660 2; c 90 438 490 2; rc 834 660 2; rc 438 490 2; done
sleep "$RUN"; shot 05-ingame
scp -q -r "$REMOTE:Projects/Cpp/darkest-hour-net/logs/client" "$OUT/client"
magick "$OUT/05-ingame-host.png" "$OUT/05-ingame-client.png" -resize 50% +append "$OUT/05-both.png"
cleanup
echo "$OUT"
