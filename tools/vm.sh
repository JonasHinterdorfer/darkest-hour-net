#!/usr/bin/env bash
# Drive the Windows test VM over VNC (localhost:5900, see vm/compose.yml).
#   tools/vm.sh shot FILE.png          screenshot
#   tools/vm.sh click X Y [right]      click (screen pixels)
#   tools/vm.sh dclick X Y             double click
#   tools/vm.sh type 'text'            type text
#   tools/vm.sh key KEY                key or chord, e.g. enter, super-r, ctrl-a, alt-f4
#   tools/vm.sh run 'command'          Win+R, type command, Enter
#   tools/vm.sh exec 'ps code' [WAIT]  run PowerShell in the VM, print its output (needs a focused
#                                      cmd/PowerShell window; avoids typing quotes/pipes over VNC)
#   tools/vm.sh status                 container state + last log line
set -euo pipefail
SHARE=$(cd "$(dirname "$0")/.." && pwd)/work/vm-share
V="timeout 120 vncdo -s 127.0.0.1::5900"
# QEMU's VNC drops Shift for shifted symbols: send them as shift-<base key> (US layout).
vtype() { python3 "$(dirname "$0")/vmtype.py" "$1" | xargs -0 -a /dev/stdin $V; }
case ${1:-} in
  shot)   $V capture "$2" ;;
  click)  $V move "$2" "$3" pause 0.2 click "$([[ ${4:-} == right ]] && echo 3 || echo 1)" ;;
  dclick) $V move "$2" "$3" pause 0.2 click 1 pause 0.1 click 1 ;;
  type)   vtype "$2" ;;
  key)    $V key "$2" ;;
  run)    $V key super-r pause 1.5; vtype "$2"; $V pause 0.5 key enter ;;
  exec)
    cp "$(dirname "$0")/../vm/share-tools/run.ps1" "$SHARE/run.ps1"
    printf '%s\n' "$2" > "$SHARE/cmd.ps1"; rm -f "$SHARE/out.txt"
    vtype "powershell -nop -ep bypass -f \\\\host.lan\\Data\\run.ps1"; $V pause 0.3 key enter
    for _ in $(seq $(( ${3:-120} * 2 ))); do grep -q '^#done' "$SHARE/out.txt" 2>/dev/null && break; sleep 0.5; done
    sed '/^#done/d' "$SHARE/out.txt" 2>/dev/null || { echo "(no output yet)"; exit 1; } ;;
  status) docker inspect -f '{{.State.Status}}' dh-windows; docker logs dh-windows 2>&1 | tail -1 ;;
  *) sed -n '2,10p' "$0"; exit 2 ;;
esac
