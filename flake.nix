{
  description = "Darkest Hour dedicated networking: DirectPlay shim, launcher, tooling";
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/ebe7efa7572dcf8cac6afe2bba35317d69a76aa6";
  outputs = { nixpkgs, ... }:
    let
      pkgs = nixpkgs.legacyPackages.x86_64-linux;
      mingw32 = pkgs.pkgsCross.mingw-msvcrt-i686;
    in {
      # Test machine without system wine (e.g. the second laptop): wine from Nix + headless display.
      devShells.x86_64-linux.remote = pkgs.mkShell {
        packages = with pkgs; [ wineWow64Packages.stable xvfb-run xorg.xvfb xdotool imagemagick python3 gnumake ];
        shellHook = ''
          export PROJ=$PWD
          export XDG_CACHE_HOME=$PROJ/.local/cache
          export XDG_DATA_HOME=$PROJ/.local/share
          export XDG_CONFIG_HOME=$PROJ/.local/config
          export WINE=$(command -v wine)
        '';
      };
      devShells.x86_64-linux.default = pkgs.mkShell {
        # System (pacman) on purpose: wine, docker, gamescope. Everything else here.
        packages = with pkgs; [
          mingw32.buildPackages.gcc   # i686-w64-mingw32-gcc / objdump
          gnumake clang-tools gdb
          xxd file binutils
          ghidra radare2
          wireshark-cli tcpdump socat nmap   # tshark, tcpdump, socat, ncat
          xvfb-run xorg.xvfb xdotool imagemagick xorg.xwininfo   # headless test display + input
          python3Packages.vncdotool                              # drive the Windows VM over VNC
          (python3.withPackages (ps: with ps; [ pefile capstone ]))
        ];
        shellHook = ''
          export PROJ=$PWD
          export XDG_CACHE_HOME=$PROJ/.local/cache
          export XDG_DATA_HOME=$PROJ/.local/share
          export XDG_CONFIG_HOME=$PROJ/.local/config
          export WINEPREFIX=$PROJ/work/prefix
          export GAME_DIR="$PROJ/work/game"
          export PYTHONDONTWRITEBYTECODE=1
          export _JAVA_OPTIONS="-Duser.home=$PROJ/.local/home"
        '';
      };
    };
}
