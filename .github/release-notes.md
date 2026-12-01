Working multiplayer for **Darkest Hour: A Hearts of Iron Game** (GOG 1.05.2), plus bigger menus and text.

## Install

**Windows**
1. Download **`dhmanager.exe`** below.
2. Run it. It finds the game by itself (or use Browse to pick the folder with `Darkest Hour.exe`).
3. Tick **Multiplayer fix**. Optionally pick a **Display** size for larger menus and text.
4. Press **Play**.

Windows may warn that the app is from an unknown publisher: choose *More info*, then *Run anyway*.

**Linux (Lutris, Wine, Proton)**
1. Download **`dhmanager`** below.
2. Make it runnable: right-click > Properties > Allow executing, or `chmod +x dhmanager`.
3. Run it, tick **Multiplayer fix**, press **Play**. **Add to app menu** (in the App section) puts it in your app launcher.

Everyone in the game needs it. The app updates itself when a new version comes out.

Prefer scripts? `dhnet-{{VERSION}}.zip` has the same files with `install.bat` / `install.sh`.

## Play together
- **Host:** Multiplayer > Internet > Host. Players connect to your port 2300 (TCP).
- **Join:** Multiplayer > Internet, type the host's IP, Join.
- Easiest over the internet: everyone installs [Tailscale](https://tailscale.com) and uses the host's Tailscale IP (the app shows it with a Copy button).
