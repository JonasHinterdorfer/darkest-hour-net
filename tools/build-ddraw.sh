#!/usr/bin/env bash
# Build cnc-ddraw (MIT, github.com/FunkyFr3sh/cnc-ddraw) at a pinned commit -> build/ddraw.dll
set -euo pipefail
cd "$(dirname "$0")/.."
REV=279a057   # tested 2026-11-30
SRC=work/src/cnc-ddraw
[[ -d $SRC ]] || git clone -q https://github.com/FunkyFr3sh/cnc-ddraw.git "$SRC"
git -C "$SRC" cat-file -e "$REV" 2>/dev/null || git -C "$SRC" fetch -q --unshallow 2>/dev/null || git -C "$SRC" fetch -q
git -C "$SRC" checkout -q "$REV"
make -s -C "$SRC" -j"$(nproc)" >/dev/null
mkdir -p build; cp "$SRC/ddraw.dll" build/ddraw.dll; cp "$SRC/LICENSE" build/LICENSE-cnc-ddraw.txt
