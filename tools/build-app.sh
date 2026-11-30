#!/usr/bin/env bash
# Build Darkest Hour Manager for Linux and Windows -> build/app/{dhmanager,dhmanager.exe}
# The app embeds dhnet.dll and cnc-ddraw, so those are built first.
set -euo pipefail
cd "$(dirname "$0")/.."
make -s -C shim
tools/build-ddraw.sh
rustup target list --installed | grep -q x86_64-pc-windows-gnu || rustup target add x86_64-pc-windows-gnu
(cd app && cargo build -q --release && cargo build -q --release --target x86_64-pc-windows-gnu)
mkdir -p build/app
cp app/target/release/dhmanager app/target/x86_64-pc-windows-gnu/release/dhmanager.exe build/app/
ls -la build/app
