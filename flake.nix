{
  description = "Darkest Hour dedicated networking: DirectPlay shim, launcher, tooling";
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/ebe7efa7572dcf8cac6afe2bba35317d69a76aa6";
  outputs = { nixpkgs, ... }:
    let
      pkgs = nixpkgs.legacyPackages.x86_64-linux;
      mingw32 = pkgs.pkgsCross.mingw-msvcrt-i686;
    in {
      devShells.x86_64-linux.default = pkgs.mkShell {
        # System (pacman) on purpose: wine, docker, gamescope. Everything else here.
        packages = with pkgs; [
          mingw32.buildPackages.gcc   # i686-w64-mingw32-gcc / objdump
          gnumake clang-tools gdb
          xxd file binutils
          ghidra radare2
          wireshark-cli tcpdump socat nmap   # tshark, tcpdump, socat, ncat
          xvfb-run xorg.xvfb xdotool imagemagick xorg.xwininfo   # headless test display + input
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
