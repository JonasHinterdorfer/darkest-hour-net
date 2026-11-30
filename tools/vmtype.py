"""Turn text into vncdo arguments (NUL separated) for the Windows VM.

QEMU's VNC server drops Shift for shifted symbols, and some vncdo key names
map to the wrong key there. Plain `type` works for every unshifted character,
so shifted symbols are sent as: keydown shift, type <unshifted key>, keyup shift.
"""
import sys

SHIFTED = dict(zip('~!@#$%^&*()_+{}|:"<>?', '`1234567890-=[]\\;\',./'))

args = []
for ch in sys.argv[1]:
    if ch in SHIFTED:
        args += ['keydown', 'shift', 'type', SHIFTED[ch], 'keyup', 'shift']
    else:
        args += ['type', ch]
sys.stdout.write('\0'.join(args))
