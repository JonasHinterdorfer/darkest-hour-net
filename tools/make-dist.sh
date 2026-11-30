#!/usr/bin/env bash
# Build the release zip: dist/dhnet-<version>.zip (never contains game files).
set -euo pipefail
cd "$(dirname "$0")/.."
make -s -C shim
tools/build-ddraw.sh
tools/build-app.sh >/dev/null
V=$(sed -n 's/#define DHNET_VERSION "\(.*\)"/\1/p' shim/dhnet.h)
D=dist/dhnet-$V; rm -rf "$D"; mkdir -p "$D"
cp build/app/dhmanager build/app/dhmanager.exe "$D/"
cp build/dhnet.dll "shim/Darkest Hour.exe.manifest" shim/dhnet.ini build/ddraw.dll display/ddraw.ini build/LICENSE-cnc-ddraw.txt \
   dist-src/README.txt dist-src/install.sh dist-src/install.bat dist-src/install.ps1 "$D/"
chmod +x "$D/install.sh"; sed -i 's/$/\r/' "$D/install.bat" "$D/install.ps1" "$D/README.txt" "$D/dhnet.ini" "$D/ddraw.ini"
(cd dist && rm -f "dhnet-$V.zip" && python3 -c "import shutil; shutil.make_archive('dhnet-$V', 'zip', '.', 'dhnet-$V')")
sha256sum "dist/dhnet-$V.zip"
