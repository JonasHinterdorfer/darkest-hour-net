dhnet - working multiplayer for Darkest Hour (GOG 1.05.2)

What it does
  Replaces the game's broken DirectPlay networking with a simple TCP connection.
  Only the HOST needs one open port (2300, TCP+UDP). Players only connect out,
  so it works over Tailscale/ZeroTier/VPNs and through home routers.
  No game files are changed; nothing is installed into Windows or Wine.

Install
  Linux (Lutris/Wine/Proton):  ./install.sh "/path/to/GOG Games/Darkest Hour"
  Windows:                     install.bat "C:\GOG Games\Darkest Hour"
  Or copy dhnet.dll, "Darkest Hour.exe.manifest" and dhnet.ini into the game folder.
  Everyone in the game needs it installed. Then start the game as usual.

Playing
  Host:  Multiplayer > Internet > Host
  Join:  Multiplayer > Internet, type the host's IP (e.g. Tailscale 100.x.y.z), Join
  Local Area also works on a real LAN.

Remove
  install.sh --uninstall GAME_DIR   /   install.bat /uninstall GAME_DIR
  (or delete dhnet.dll and "Darkest Hour.exe.manifest")

Settings: dhnet.ini (port, extra hosts, logging). Problems: send dhnet.log.
Not yet: rejoining a game that already started.
