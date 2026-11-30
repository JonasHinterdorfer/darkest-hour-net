# Environment

Decided with the user on 2026-11-30.

## Toolchain
- Project Nix flake (`flake.nix`) + direnv (`.envrc` = `use flake`). nixpkgs is
  pinned to the same revision as `~/.dotfiles/flake.lock` (an unpinned
  `nixpkgs-unstable` hit the GitHub API rate limit, and the store already has this rev).
- From the flake: `i686-w64-mingw32-gcc` (pkgsCross.mingw-msvcrt-i686), make,
  gdb, binutils, xxd, file, Ghidra, radare2, tshark, tcpdump, socat, ncat (nmap),
  Xvfb + xdotool + ImageMagick (headless test display), Python with pefile + capstone.
  No venv, no `pip --user`.
- From the system (pacman), by agreement: `wine` (11.23, already installed),
  `docker` (already installed, for the Windows VM later), `gamescope` (not
  installed yet; needs the user's sudo when the display work gets to it).
- In non-interactive shells: `export PATH=$HOME/.local/state/nix/profile/bin:$PATH`
  then `nix develop -c <cmd>`.

## Project-local state
`tools/run-game.sh` sets `XDG_CACHE_HOME`, `XDG_DATA_HOME`, `XDG_CONFIG_HOME` to
`.local/` for wine/umu only (the devshell must not: nvim, git, rbw would lose
their config). The devshell disables winemenubuilder and sets `WINEPREFIX` inside `work/`. Java (Ghidra) home is redirected to
`.local/home`. Nothing is written to dotfiles.

## Layout
`~/Projects/Cpp/darkest-hour-net` (layout from the brief). `work/`, `logs/`,
`build/`, `.local/` are gitignored. Game files are never committed.

| Path | What |
|---|---|
| `work/game-orig/` | pristine copy of `drive_c/GOG Games/Darkest Hour`, `chmod -R a-w` |
| `work/game/` | working copy used by tests (settings.cfg changed: windowed) |
| `work/prefix/` | copy of the Lutris/umu prefix (GE-Proton 11 format) |
| `work/prefix-sys/` | btrfs reflink copy of `work/prefix`, upgraded by system wine 11.23 |

Source: Lutris game `darkest-hour-a-hearts-of-iron-gog`, prefix
`~/Games/gog/darkest-hour-a-hearts-of-iron-game` (never modified).

Gotcha: in umu prefixes `pfx` is a symlink to `.`. Copy the prefix directory
itself, never `pfx` (copying `pfx` produces a symlink back into the parent).

## Wine runners
- The user plays through Lutris -> umu-run -> GE-Proton11-12.
- Proton's `files/bin/wine` does not work outside the Steam runtime (no
  FreeType, no X driver -> crash). Tests use system wine on `work/prefix-sys`.
  A umu/Proton test pass is still needed before release.
- Test instances run in a private Xvfb (`:90`, 16-bit depth, see findings) so
  they never touch the user's desktop; driven with xdotool, screenshots with
  `magick import -window root`.

## Windows VM (set up 2026-11-30)
- `vm/compose.yml`: dockurr/windows, VERSION 11e (Windows 11 Enterprise Evaluation,
  90 days, rebuild when it expires), 6 GB RAM, 4 cores, 40 GB disk.
- State in `work/vm/storage` (gitignored, `chattr +C` because btrfs CoW hurts VM disks).
- `work/vm-share` -> `Z:` in Windows: game copy (no Kaiserreich) + release zip.
- `vm/oem/install.bat` runs once after setup: enables LegacyComponents/DirectPlay
  (baseline only), opens the firewall for port 2300.
- Ports: VNC 127.0.0.1:5900 (driven with `tools/vm.sh`, vncdotool from the flake),
  web viewer 127.0.0.1:8006, RDP 127.0.0.1:3389. The VM's game port 2300 is published
  as host port 2310 (publishing 2300 would block a Linux host on this machine).
- Virtual sound card (the game needs one). Share: `\\host.lan\Data` (Z: is not
  always connected after a reboot). SMB client caching is off (OEM script) so files
  written on the host show up at once.
- Driving it: `tools/vm.sh type` (QEMU's VNC loses Shift for symbols; vmtype.py holds
  Shift explicitly), `tools/vm.sh exec 'PowerShell'` runs a script from the share in the
  focused console window and prints its output.
- The Docker image itself lives in Docker's own storage (/var/lib/docker), the only
  thing outside the project.
- Windows login: tester / tester (local test VM only).
