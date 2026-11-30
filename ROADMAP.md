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

1. **Rejoin a running game.** Today nobody can join once the game has started, so a player
   who drops out cannot come back. Plan: the host sends the current save to the joining
   player automatically, and the game lets them back in.
2. **Clearer errors.** Tell the player in the app when hosting fails (port already in use)
   or a join finds nothing, instead of only writing it to the log.
3. **Polish the app.** Icon, a Linux desktop entry, a settings page for `dhnet.ini`
   (port, extra hosts).

## Later

- **Dedicated host / relay.** A small server that hosts games or relays them, so nobody
  needs an open port or has to share an IP. Possibly a simple list of open games.
- **Save backups.** Automatic copies of multiplayer saves.
- **Desync check.** Notice when players' games drift apart.
- **More tested setups.** Steam version, mods such as Kaiserreich, more Linux distributions.

## Maybe

Changes to the game's own rules (for example host migration or voting on pause) would need
changes to the game program itself. We will only look at those after the items above, and
only if they can be done safely.

Ideas and bug reports are welcome as [issues](https://github.com/MatyasZsombor/darkest-hour-net/issues).
