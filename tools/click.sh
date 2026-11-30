#!/usr/bin/env bash
# tools/click.sh DISPLAY X Y [WAIT_S] [SHOT.png] -- click in a test display, optionally screenshot after WAIT_S
set -eu
DISPLAY=:$1 xdotool mousemove "$2" "$3" sleep 0.2 click 1
sleep "${4:-2}"
[[ -n ${5:-} ]] && DISPLAY=:$1 magick import -window root "$5"
exit 0
