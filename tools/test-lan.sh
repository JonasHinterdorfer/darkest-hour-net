#!/usr/bin/env bash
# One-command two-instance test: host on :90 (work/game, work/prefix-sys), client on :91 (work/game2, work/prefix2).
#   tools/test-lan.sh [lan|ip] [RUN_SECONDS]
# lan: Local Area + broadcast discovery.  ip: Internet + client types $HOST_IP (default: this machine's Tailscale IP).
# Flow: host -> scenario 1936 -> UK; client joins -> France; host Start; dismiss dialogs; run; collect logs + screenshots.
# Coordinates are for a 1920x1080 screen (UI is a fixed 1024x768 block, centred).
set -euo pipefail
cd "$(dirname "$0")/.."
MODE=${1:-lan} RUN=${2:-60}
HOST_IP=${HOST_IP:-$(ip -4 -br addr show tailscale0 2>/dev/null | awk '{print $3}' | cut -d/ -f1)}
OUT=logs/test-$MODE-$(date +%Y%m%d-%H%M%S); mkdir -p "$OUT"
c() { tools/click.sh "$@"; }
shot() { DISPLAY=:$1 magick import -window root "$OUT/$2.png"; }
cleanup() { WINEPREFIX=$PWD/work/prefix-sys wineserver -k 2>/dev/null || true; WINEPREFIX=$PWD/work/prefix2 wineserver -k 2>/dev/null || true; pkill -x Xvfb || true; }
cleanup; sleep 1

tools/run-game.sh -d 90 -g work/game  -p work/prefix-sys "${OUT#logs/}/host"   >/dev/null
tools/run-game.sh -d 91 -g work/game2 -p work/prefix2    "${OUT#logs/}/client" >/dev/null
sleep 45; shot 90 01-host-menu; shot 91 01-client-menu

if [[ $MODE == lan ]]; then
  c 90 964 680 3; c 90 964 600 6; c 90 964 600 8                 # Multiplayer > Local Area > Host
  c 91 964 680 3; c 91 964 600 12                                # Multiplayer > Local Area (list fills)
  shot 91 02-client-list; c 91 964 704 15                        # Join first game in list
else
  c 90 964 680 3; c 90 964 640 4; c 90 964 600 8                 # Multiplayer > Internet > Host
  c 91 964 680 3; c 91 964 640 4                                 # Multiplayer > Internet
  DISPLAY=:91 xdotool mousemove 962 751 click 1 key End $(printf 'BackSpace %.0s' {1..40}) type "$HOST_IP"
  shot 91 02-client-ip; c 91 964 640 15                          # Join
fi
shot 90 03-host-lobby; shot 91 03-client-lobby
c 90 586 436 20                                                  # scenario 1936
c 90 750 280 3; c 91 786 280 4                                   # UK / France
c 90 1384 902 60                                                 # Start
shot 90 04-host-loaded; shot 91 04-client-loaded
for d in 90 91; do c $d 834 660 2; c $d 438 490 2; done          # START GAME!, Okay
sleep "$RUN"; shot 90 05-host-ingame; shot 91 05-client-ingame
for r in host client; do python3 -I tools/msgstats.py "$OUT/$r/dhnet.log" > "$OUT/$r/msgstats.txt"; done
magick "$OUT/05-host-ingame.png" "$OUT/05-client-ingame.png" -resize 50% +append "$OUT/05-both.png"
cleanup
echo "$OUT"
