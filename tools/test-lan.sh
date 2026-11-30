#!/usr/bin/env bash
# One-command two-instance test: host on :90 (work/game, work/prefix-sys), client on :91 (work/game2, work/prefix2).
#   tools/test-lan.sh [lan|ip] [RUN_SECONDS]
# lan: Local Area + broadcast discovery.  ip: Internet + client types $HOST_IP (default: this machine's Tailscale IP).
# Flow: host -> scenario 1936 -> UK; client joins -> France; host Start; dismiss dialogs; run; collect logs + screenshots.
# HOST_OPTS adds run-game.sh options for the host, e.g. HOST_OPTS="-P -p work/prefix -g work/game-p" HOST_DEPTH=24
#   runs the host under umu/GE-Proton (fullscreen game copy, 24-bit display).
# Coordinates are for a 1920x1080 screen (UI is a fixed 1024x768 block, centred).
set -euo pipefail
cd "$(dirname "$0")/.."
MODE=${1:-lan} RUN=${2:-60}
HOST_IP=${HOST_IP:-$(ip -4 -br addr show tailscale0 2>/dev/null | awk '{print $3}' | cut -d/ -f1)}
OUT=logs/test-$MODE-$(date +%Y%m%d-%H%M%S); mkdir -p "$OUT"
# HOST_PORT: host listens there (client keeps 2300; use HOST_IP=ip:port)
# HOST_DY: vertical click offset for the host (fullscreen has no title bar, so its UI sits 40 px higher: use -40)
c() { local d=$1 x=$2 y=$3; shift 3; [[ $d == 90 ]] && y=$((y + ${HOST_DY:-0})); tools/click.sh "$d" "$x" "$y" "$@"; }
shot() { DISPLAY=:$1 magick import -window root "$OUT/$2.png"; }
cleanup() { for p in $(pgrep -x 'Darkest Hour.ex'); do [[ $(readlink /proc/$p/cwd) == "$PWD/work/game-p" ]] && kill $p; done || true; WINEPREFIX=$PWD/work/prefix-sys wineserver -k 2>/dev/null || true; WINEPREFIX=$PWD/work/prefix2 wineserver -k 2>/dev/null || true; pkill -x Xvfb || true; }
cleanup; sleep 1

DEPTH=${HOST_DEPTH:-16} ${HOST_PORT:+env DHNET_PORT=$HOST_PORT} tools/run-game.sh -d 90 -g work/game -p work/prefix-sys ${HOST_OPTS:-} "${OUT#logs/}/host" >/dev/null
tools/run-game.sh -d 91 -g work/game2 -p work/prefix2    "${OUT#logs/}/client" >/dev/null
# wait until both games reached the main menu (DirectPlay objects are created there), max 180 s
for i in $(seq 180); do grep -q "SetSessionDesc" "$OUT/host/dhnet.log" "$OUT/client/dhnet.log" 2>/dev/null && \
  [[ $(grep -l "SetSessionDesc" "$OUT/host/dhnet.log" "$OUT/client/dhnet.log" | wc -l) == 2 ]] && break; sleep 1; done
sleep 8
c 90 200 1000 2; c 91 200 1000 2   # focus click on empty space (fullscreen windows swallow the first click)
shot 90 01-host-menu; shot 91 01-client-menu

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
for d in 90 91; do tools/click.sh $d 834 660 2; tools/click.sh $d 438 490 2; done   # START GAME!, Okay (in-game dialogs: no HOST_DY)
sleep "$RUN"; shot 90 05-host-ingame; shot 91 05-client-ingame
for r in host client; do python3 -I tools/msgstats.py "$OUT/$r/dhnet.log" > "$OUT/$r/msgstats.txt"; done
magick "$OUT/05-host-ingame.png" "$OUT/05-client-ingame.png" -resize 50% +append "$OUT/05-both.png"
[[ -n ${KEEP:-} ]] || cleanup   # KEEP=1: leave both games running for manual steps
echo "$OUT"
