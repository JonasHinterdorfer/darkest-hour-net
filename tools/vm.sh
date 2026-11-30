#!/usr/bin/env bash
# Drive the Windows test VM over VNC (localhost:5900, see vm/compose.yml).
#   tools/vm.sh shot FILE.png          screenshot
#   tools/vm.sh click X Y [right]      click (screen pixels)
#   tools/vm.sh dclick X Y             double click
#   tools/vm.sh type 'text'            type text
#   tools/vm.sh key KEY                key or chord, e.g. enter, super-r, ctrl-a, alt-f4
#   tools/vm.sh run 'command'          Win+R, type command, Enter
#   tools/vm.sh status                 container state + last log line
set -euo pipefail
V="vncdo -s 127.0.0.1::5900"
case ${1:-} in
  shot)   $V capture "$2" ;;
  click)  $V move "$2" "$3" pause 0.2 click "$([[ ${4:-} == right ]] && echo 3 || echo 1)" ;;
  dclick) $V move "$2" "$3" pause 0.2 click 1 pause 0.1 click 1 ;;
  type)   $V type "$2" ;;
  key)    $V key "$2" ;;
  run)    $V key super-r pause 1.5 type "$2" pause 0.5 key enter ;;
  status) docker inspect -f '{{.State.Status}}' dh-windows; docker logs dh-windows 2>&1 | tail -1 ;;
  *) sed -n '2,10p' "$0"; exit 2 ;;
esac
