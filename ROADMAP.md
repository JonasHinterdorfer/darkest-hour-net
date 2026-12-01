# Roadmap

What is done, what comes next, and what might come later. The detailed technical plan is
in [docs/plan.md](docs/plan.md).

## Done (0.2.0)

- **Multiplayer that works.** Our own replacement for DirectPlay: one TCP connection to
  the host, only the host needs an open port. Tested Windows and Linux in both directions,
  over Tailscale, and with Lutris/Proton.
- **Bigger menus and text.** The game renders at 1366x768 or 1600x900 and is scaled to the
  full screen.
- **Darkest Hour Manager app.** Finds the game, switches for the fix and the display,
  Play button, shows your Tailscale IP, updates itself from GitHub.
- **Automatic releases.** Every version tag builds and publishes the downloads.

## Next

1. **Continue after a drop.** Done in 0.2.3: the host loads the last save and everyone joins
   again; the game sends the save to the players itself, and players who join late now
   get it too (see the README). Joining a game that is still running is not possible
   without changing the game program itself.
2. **Clearer errors.** Done for hosting (0.2.2: port warning, message in game, port setting).
   Still to do: say why a join found nothing.
3. **Polish the app.** Done in 0.2.4: icon, Linux app menu entry, Advanced settings
   (extra hosts, logging).

## Later

- **Dedicated host / relay.** A small server that hosts games or relays them, so nobody
  needs an open port or has to share an IP. Possibly a simple list of open games.
- **Save backups.** Automatic copies of multiplayer saves (the autosave is overwritten),
  and a "continue last game" helper in the app.
- **Desync check.** Notice when players' games drift apart.
- **More tested setups.** Steam version, mods such as Kaiserreich, more Linux distributions.

## Maybe

Changes to the game's own rules (for example host migration or voting on pause) would need
changes to the game program itself. We will only look at those after the items above, and
only if they can be done safely.

Ideas and bug reports are welcome as [issues](https://github.com/MatyasZsombor/darkest-hour-net/issues).
