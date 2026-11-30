"""Summarise game messages in a dhnet.log: count and byte total per (direction, game msg type).
Game payload header (observed): u16 length, u16 type. Usage: msgstats.py LOG [START_LINE]"""
import sys, re, collections
lines = open(sys.argv[1], errors="replace").read().splitlines()[int(sys.argv[2]) if len(sys.argv) > 2 else 0:]
stats = collections.Counter(); size = collections.Counter(); first = {}
d = None
for ln in lines:
    if "::Send(" in ln or "::SendEx(" in ln: d = "send"
    elif "::Receive(" in ln and "= 00000000" in ln: d = "recv"
    m = re.search(r"    data \[(\d+)\] ((?:[0-9a-f]{2} ){4})", ln)
    if m and d:
        b = bytes.fromhex(m.group(2)); t = int.from_bytes(b[2:4], "little")
        k = (d, t); stats[k] += 1; size[k] += int(m.group(1)); first.setdefault(k, ln.split()[0]); d = None
for k in sorted(stats):
    print(f"{k[0]:4} type=0x{k[1]:04x} n={stats[k]:6} bytes={size[k]:9} first_t={first[k]}")
