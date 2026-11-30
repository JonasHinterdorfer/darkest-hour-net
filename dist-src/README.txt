dhnet - working multiplayer for Darkest Hour (GOG 1.05.2)

What it does
  Replaces the game's broken DirectPlay networking with a simple TCP connection.
  Only the HOST needs one open port (2300, TCP+UDP). Players only connect out,
  so it works over Tailscale/ZeroTier/VPNs and through home routers.
  No game files are changed; nothing is installed into Windows or Wine.

Easiest: the app
  Windows: run dhmanager.exe.   Linux: run ./dhmanager.
  It finds the game (GOG, Lutris, Wine), and has switches for the multiplayer
  fix and the display size, a Play button, your Tailscale IP to send to friends,
  and an Update button when a newer version is installed by someone.
  Nothing to install; you can keep the file anywhere.

Install with scripts instead
  Windows:  double-click install.bat (asks for the game folder and display size), or
            install.bat "C:\GOG Games\Darkest Hour"
  Linux (Lutris/Wine/Proton):
            ./install.sh "/path/to/drive_c/GOG Games/Darkest Hour"
  Everyone in the game needs it installed. Then start the game as usual.

Bigger menus and text (optional)
  The game's menus are drawn for 1024x768 and its text is tiny on big screens.
  With --display the game renders at a lower resolution and the picture is scaled
  sharply to your whole screen (cnc-ddraw, MIT license, see LICENSE-cnc-ddraw.txt):
    Windows:  install.bat "C:\GOG Games\Darkest Hour" -Display 1366x768
    Linux:    ./install.sh --display 1366x768 "/path/to/.../Darkest Hour"
  1366x768 = everything 1.4x larger (recommended for 1920x1080 screens),
  1600x900 = 1.2x larger and more map visible. "off" restores your old resolution.
  Fine-tuning (window mode, filter): ddraw.ini in the game folder.
  Alt+Enter switches between fullscreen and a window.

Playing
  Host:  Multiplayer > Internet > Host
  Join:  Multiplayer > Internet, type the host's IP (e.g. Tailscale 100.x.y.z), Join
  Local Area also works on a real LAN.

Remove
  install.sh --uninstall GAME_DIR   /   install.bat GAME_DIR -Uninstall
  This also undoes the display option.

Settings: dhnet.ini (port, extra hosts, logging). Problems: send dhnet.log.
Not yet: rejoining a game that already started.
