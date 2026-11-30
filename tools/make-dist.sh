#!/usr/bin/env bash
# Build the release zip: dist/dhnet-<version>.zip (never contains game files).
set -euo pipefail
cd "$(dirname "$0")/.."
make -s -C shim
V=$(sed -n 's/#define DHNET_VERSION "\(.*\)"/\1/p' shim/dhnet.h)
D=dist/dhnet-$V; rm -rf "$D"; mkdir -p "$D"
cp build/dhnet.dll "shim/Darkest Hour.exe.manifest" shim/dhnet.ini dist-src/README.txt dist-src/install.sh dist-src/install.bat "$D/"
chmod +x "$D/install.sh"; sed -i 's/$/\r/' "$D/install.bat" "$D/README.txt" "$D/dhnet.ini"
(cd dist && rm -f "dhnet-$V.zip" && python3 -c "import shutil; shutil.make_archive('dhnet-$V', 'zip', '.', 'dhnet-$V')")
sha256sum "dist/dhnet-$V.zip"
