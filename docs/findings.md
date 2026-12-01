# Findings

Every entry says how it was verified. "Hypothesis" marks anything unverified.

## Game build (verified: sha256sum, pefile version resource)
GOG installer `setup_darkest_hour_a_hearts_of_iron_game_1.05.1_(31339).exe`,
GOG id 1445505773. The in-game title shows `Darkest Hour v 1.05.2 (KVZZ)`.

| File | Size | SHA-256 |
|---|---|---|
| Darkest Hour.exe | 4730956 | 7a1ae8bb802377b6c9ec808f420ace58475d1816464390422cf97ad450a51eb4 |
| Darkest Hour Launcher.exe | 113664 | 8478ca86f5e566493953f7afedcd59531614d86f70f8b1273c0548450b703738 |
| libbz2.dll | 368681 | 0a7d0096f1be24c0c745d04b5a3645b1cc68b09550835bd03e798f4e4ac72cdf |

- `Darkest Hour.exe`: PE32 i386 GUI, MSVC 6 linker, TimeDateStamp 2022-06-08,
  FileVersion 1.05.2, no relocations, no ASLR/DEP flags, no embedded manifest
  (resource types present: 3, 5, 14, 16; no 24).
- `Darkest Hour Launcher.exe` is a .NET settings launcher that edits
  `settings.cfg`. The game itself is `Darkest Hour.exe`.
- These are the only hashes we support until others are tested.

## Networking: DirectPlay 4 through COM (verified)
- Import table (objdump -p, pefile): WS2_32, DDRAW, DSOUND, WINMM, KERNEL32,
  USER32, GDI32, ole32. **No dplayx.dll / dpnet.dll import.**
- `0x57afcb`: `CoCreateInstance(CLSID_DirectPlay, NULL, CLSCTX_INPROC_SERVER,
  IID_IDirectPlay4A, this+0xbc4)`, then `CoCreateInstance(CLSID_DirectPlayLobby,
  ..., IID_IDirectPlayLobby3A, this+0xbc8)` (disassembly; GUID xrefs via
  `tools/guid_xrefs.py`).
- DirectPlay 8 GUIDs (CLSID_DirectPlay8Peer/Client/Server, IID_IDirectPlay8Peer)
  are in .rdata but have **no code references**: leftover linker data.
- Service providers referenced: DPSPGUID_TCPIP (`0x57b5bf`, `0x57cae5`) and
  DPSPGUID_IPX.
- Separate raw WinSock code: `Bsocket.cpp` and `ClientLobby.cpp` (source paths
  in strings) plus `EURONET_*` UI strings, which belong to the old Paradox
  "EuroNet" metaserver lobby (the menu's "Internet" button, hypothesis).
  It is not the game protocol.

## How DirectPlay gets loaded (verified)
- The prefix has **native Microsoft dplayx.dll** (230400 bytes, 2004, in
  syswow64; `winetricks.log` lists `directplay`).
- Registry: `CLSID\{D1EB6D20-...}\InprocServer32 = C:\windows\system32\dplayx.dll`
  (an absolute path), so a DLL next to the exe is NOT picked up by CoCreateInstance.
- **Registration-free COM works under Wine**: `Darkest Hour.exe.manifest` next
  to the exe, mapping both CLSIDs to `dhnet.dll`, makes the game load our DLL
  (verified on 2026-11-30 with system wine 11.23: dhnet.log shows
  DllGetClassObject for both CLSIDs, then CreateInstance with IID_IDirectPlay4A
  and IID_IDirectPlayLobby3A). Not yet verified on real Windows or under Proton.

## Observed DirectPlay call flow (logs/smoke6/dhnet.log, proxy mode)
Application GUID: `{E8DACC40-CF21-11D3-9D65-0020FE00A77D}`.

Startup: create DP4A and Lobby3A, `SetSessionDesc` (fails with 0x88770140:
not connected yet; harmless).

Multiplayer > Local Area:
1. The objects are released and recreated, then `EnumConnections`.
2. `Lobby::CreateCompoundAddress` with [DPAID_ServiceProvider = TCP/IP,
   DPAID_INet = ""] (an empty host means broadcast), called first with a NULL
   buffer for the size, then for real (81 bytes).
3. `InitializeConnection(address, 0)` (takes about 3 s under Wine).
4. `EnumSessions(filter app=E8DACC40..., timeout 0, flags 0x90 = ASYNC |
   RETURNSTATUS)` polled continuously while the lobby screen is open.

Host:
5. `Open(desc, 0x82 = DPOPEN_CREATE | DPOPEN_RETURNSTATUS)`, session flags
   0x40 (DPSESSION_KEEPALIVE), max 32 players, session name = player name,
   dwUser1/2 used.
6. `CreatePlayer(&id, name, hEvent=0x12c, NULL, 0, 0)`: receive is event-driven.
7. Continuous `EnumPlayers` polling (flags 0x8 and 0x10).
8. `Send(from=self, to=0 (DPID_ALLPLAYERS), flags=1 (GUARANTEED), 104 bytes)`.
   The payload contains the player name, so it's a game-level lobby message.

Join (client, logs/client/dhnet.log): `Open(desc with guidInstance of the
found session, 0x1 = DPOPEN_JOIN)`, `CreatePlayer` (event 0x12c), then a 20-byte
`Send` to all. Receive is called with flags 0x1 (DPRECEIVE_ALL), first with a
NULL buffer to get the size (DPERR_BUFFERTOOSMALL 0x8877001e), then for real.

## Two-instance test (verified 2026-11-30, `tools/test-lan.sh`)
Two instances on one machine (separate prefixes, Xvfb :90/:91), stock native
DirectPlay through our logging proxy: LAN host, join, scenario 1936, UK vs
France, start, both play into January 1936. Screenshots in logs/test-lan-*.
So **DirectPlay itself works under Wine**; the failure is specific to crossing machines.

Game message format (observed in Send/Receive payloads): `u16 length, u16 type`,
then type-specific data. Types 0x0000-0x0203 seen, all messages <= 212 bytes.

Traffic shape:
- Lobby/start of a NEW scenario: about 70 KB in total, no large message: each side loads
  the scenario locally. (A saved game is different: see "Saved games and rejoin".)
- In game (first ~60 s after start): host -> client about 3.5 MB in ~80 message
  types (e.g. 0x006b x23k, 0x0202 x3.3k at 179 B, 0x0086 x4.2k);
  client -> host only ~40 KB (its own country's actions).
- Interpretation (hypothesis, strong): **host-authoritative event replication**.
  The host simulates (including AI) and broadcasts events, and the client sends
  its commands. Not pure lockstep. A rejoin still needs a matching start state
  because nothing snapshots it over the network.
- 0x0132 (20 B) is exchanged periodically by both sides (heartbeat/time sync, hypothesis).

## Native DirectPlay transport (verified with ss, 2026-11-30)
Multiplayer > Internet has an "Enter IP" field (remembered value from an earlier
session: <an old address>). Joining via this machine's Tailscale IP works on one machine.
Sockets during the session:
- host: TCP listen 47624 (dplaysvr.exe), TCP listen 2300 (game), UDP 2350.
- client: TCP listen 2301.
- **The host opens a TCP connection back to the client's listening port** (2301)
  in addition to the client's connection to the host's 2300.
So the stock transport needs inbound connectivity on BOTH sides (47624 + 2300-2400
on the host, 2300-2400 on every client). Any client-side firewall (e.g. Windows
Defender) or NAT breaks the join. Most likely cause of the Tailscale failure
(hypothesis: not reproduced across two machines yet).

## Display (partly verified)
- `settings.cfg` (plain text, CRLF): resolution preset (0 = 1024x768 ... 5 =
  1600x1024, 6 = custom width/height on the next two lines), display mode
  (0 fullscreen, 1 windowed), "refresh map on resolutions higher than 1024x768".
  The user's copy is set to custom 1920x1080 fullscreen.
- Windowed mode on a 24/32-bit X screen fails with "Fatal error: Could not
  initialize Video!". On a 16-bit Xvfb it works. Surfaces are created at
  desktop depth, so the engine evidently needs 16 bpp in windowed mode
  (hypothesis on the exact check: not yet traced).
- The menu is a fixed 1024x768 image centred on a 1920x1080 screen: UI art is
  not scaled (screenshot logs/smoke6/shot1.png).

## Wine notes
- Proton's wine run directly (outside the Steam runtime) crashes: no FreeType,
  X driver fails to load, page fault at 0x411c23 after window creation fails.
- System wine 11.23 on a reflinked prefix copy upgrades the prefix on first
  start and shows the wine-mono prompt (disabled with `mscoree,mshtml=`).

## Stage 1 transport (verified 2026-11-30, headless, one machine)
`DHNET_MODE=net` (the default): dhnet.dll implements IDirectPlay4A and
IDirectPlayLobby3A itself; the system dplayx is never loaded.
- `tools/test-lan.sh lan`: discovery by broadcast, join, scenario, start, play. OK.
- `tools/test-lan.sh ip`: client types the host's Tailscale IP. OK (~33k messages
  in the first 30 s of play).
- System messages produced match native sizes exactly: CREATEPLAYERORGROUP 58 bytes,
  SETSESSIONDESC 94 bytes.
- Methods the game used in these runs: all implemented, no UNIMPLEMENTED in the logs.
- Bug found and fixed: the network thread blocked in recvfrom() while holding the
  lock (a socket handle was reused after Open recreated the UDP socket). All sockets
  are non-blocking now.
- At game start the host sets session flags 0x61 (JOINDISABLED | NEWPLAYERSDISABLED);
  our host refuses joins then (DPERR_NONEWPLAYERS), same as native. Rejoin = stage 2.

## Cross-machine and Proton (verified 2026-11-30)
- laptop A (host, system wine 11.23) <-> laptop B (client, Nix wine 11.0, FRESH prefix
  without native DirectPlay), different physical networks, Tailscale via DERP relay
  "fra": join, 1936 start, played to 17 Jan 1936, ~80k messages each way, no errors
  (`tools/test-remote.sh <ssh-host>`, logs/test-remote-20261130-103712).
- Host under umu-run + GE-Proton11-12 on a copy of the Lutris prefix, client under
  system wine, Internet mode via Tailscale IP: scenario loaded on both, messages flow
  (logs/test-ip-20261130-111832). The manifest + dhnet.dll load under Proton too.
- Headless Proton quirks (test-only): windowed mode on a 16-bit Xvfb crashes
  (no GL pixel format in the container), so the Proton instance runs fullscreen on
  24-bit Xvfb; its menu UI is 40 px higher than in windowed mode (HOST_DY=-40), and
  the root-window screenshot of the first frames is scrambled.

## Display scaling (verified 2026-11-30, Wine)
- The exe imports only `ddraw.dll!DirectDrawCreate` for graphics, so a replacement
  ddraw.dll in the game folder takes over presentation. cnc-ddraw (MIT, pinned
  279a057, built with our mingw by `tools/build-ddraw.sh`) works: game set to
  1366x768 fullscreen (settings.cfg lines 4-7: `6`, W, H, `0`), cnc-ddraw
  `fullscreen=true maintas=true` scales to 1920x1080; mouse mapping correct; menus,
  scenario screen and the in-game map checked (logs/d3/*.png).
- 1366x768: the 768 px menu art fills the screen height; everything 1.4x.
- Wine needs `ddraw=native,builtin`; the installer writes it per exe into the prefix
  (`HKCU\Software\Wine\AppDefaults\Darkest Hour.exe\DllOverrides`, user.reg backed
  up), so it works with any launcher (Lutris starts `Darkest Hour Launcher.exe`).
  Windows loads ddraw.dll from the game folder without help (not a KnownDLL).
- install/`off`/uninstall restore settings.cfg byte-identically (tested).

## Windows (verified 2026-11-30, Windows 11 Enterprise eval VM)
- Game (GOG 1.05.2) runs with dhnet.dll + manifest and cnc-ddraw from the game
  folder; no registration, nothing installed into Windows.
- Windows client joins Linux host over Internet/IP: joined, 1936 UK vs France, ~68k
  messages (logs/wintest/win-client-linux-host.png).
- Windows host, Linux client (typed `127.0.0.1:2310`, the VM's published port):
  joined, played into January 1936, ~33k messages (logs/wintest/win-host-linux-client.png).
- The game refuses to start without a sound card ("HOI has encountered a problem with
  your sound card"); the VM gets a virtual Intel HDA device (vm/compose.yml ARGUMENTS).
- No Windows Firewall prompt appeared when hosting (the VM has an allow rule for 2300;
  a real PC may still show the prompt once - "Allow" is needed for hosting).

## Discovery fixes found by the Windows test (dhnet 0.2.0)
- UDP enum replies can be lost when the host has several networks: the request reached
  the host's Tailscale IP from Docker's network, the reply left with the Docker-side
  source address, and the VM's NAT/firewall dropped it. TCP was fine. Fix: when an IP
  is typed, the client also asks over TCP (`F_ENUMQ`/`F_ENUMR` on the game port);
  hosts with older dhnet just ignore it and UDP still works for LAN broadcast.
- The client used the port the host announces; behind port forwarding (Docker publish,
  router mapping) that is wrong. Now: the source port of the UDP reply, or the typed port.
- Hosting silently fails when the port is taken (here: Docker held 2300). The game just
  stays on the menu; only dhnet.log says "cannot listen on port". To surface in the app.

## Darkest Hour Manager app (app/, Rust + egui)
- Linux: OpenGL (glow), linked with the system cc -> plain Arch binary.
- Windows: wgpu with DX12; the VM (no GPU driver) only has OpenGL 1.1, and egui's glow
  needs 2.0+ ("egui_glow requires opengl 2.0+"), so glow is not an option there.
  DX12 falls back to WARP (software).
- Embeds dhnet.dll, manifest, dhnet.ini, ddraw.dll, ddraw.ini; detects different
  installed versions and offers Update.

## Saved games and rejoin (verified 2026-11-30)
- When any player drops (connection lost, crash), the game shows everyone "Connection Lost
  ... If the Host saved the game you will be able to reconnect and continue that saved game.
  This game will however quit now!" (seen on the host when the client was killed; the text
  is the same generic one for host and clients). The game has no join-in-progress: the
  host sets JOINDISABLED | NEWPLAYERSDISABLED at start. Continuing = load a save.
- Saves: `<game>\<MODDIR>\<mod>\scenarios\save games\NAME.eug` (+ `.eug.cfg`), MODDIR and
  mod from settings.cfg lines 14/15 (default `Mods`, `Darkest Hour Full`). ~11 MB in 1936.
  Game Management (F10 in game) > Save. Only the host's save matters.
- Lobby: the host's game announces the pick with message type 0x0002, 156 bytes, the path
  at offset 20: `scenarios\save games\NAME` (no extension) or `scenarios\...` for a scenario.
- **The game transfers saves itself**: if a player lacks the save, the host sends it
  bzip2-compressed (libbz2.dll) as ~2 KB messages (11.1 MB save -> 326 x 2072 bytes,
  ~670 KB, a few seconds); the client writes NAME.eug. A player who already has an
  identical file gets nothing. A player with a DIFFERENT file of the same name gets the
  host's file too, and the game overwrites theirs without asking (verified: client's
  "United Kingdom_1936_January_21.eug" replaced by a 1933 save, host picked it, the client
  received the host's version and showed the 1936 save, logs/rejoin6). Loading the save and playing on works over dhnet
  (UK/France, played from 21 Jan to mid-Feb 1936).
- Catch: the pick is announced once. A player who joins after it sees "No scenario chosen
  by host" until the host picks again. Since 0.2.3 the host shim keeps the last 0x0002
  message and sends it to each later joiner; the host's game then re-announces and sends
  the save on its own (verified: late joiner got the save and played,
  logs/rejoin/late-join-save-ingame.png).

## Starting Lutris installs from the app (2026-12-01)
- The GOG Lutris install points at `Darkest Hour Launcher.exe` (mod picker); the mod is
  already in settings.cfg, so the app starts `Darkest Hour.exe` directly.
- The yml's top-level `slug:` can differ from the library slug in pga.db (seen: `...-gog`
  in the yml, `...-game` in the library): `lutris lutris:rungame/<yml slug>` then quits with
  "No game found in library". Fallback launch uses `lutris:rungameid/<id>` (pga.db by configpath).
- Lutris 0.5.22 with no wine version set runs the game on GE-Proton via umu. The app runs
  `umu-run "Darkest Hour.exe"` with WINEPREFIX, PROTONPATH=newest GE-Proton,
  GAMEID=umu-default, STORE=gog, UMU_RUNTIME_UPDATE=0: main menu after ~11 s.
- GE-Proton 11-16 renders ddraw through D7VK (Vulkan); without cnc-ddraw on a display with
  no Vulkan (Xvfb) the screen stays black. Tests in Xvfb use GE-Proton 11-12.
- White window, game blocked with 0 CPU (laptop A, real Xwayland, Intel iris, Mesa 26.3):
  no lib32-mesa/lib32-vulkan-intel installed, so Proton's 32-bit side finds no GPU
  ("iris: driver missing", "Failed to find any Vulkan GPU", "EGL support is disabled") and
  winex11 hangs before the first frame, with any cnc-ddraw renderer and with Proton's own
  ddraw. Not visible in Xvfb (software rendering). Fix: PROTON_USE_WOW64=1 (32-bit game on
  64-bit drivers): main menu, cnc-ddraw scaling works. The app sets it (0.2.7).
