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

Not yet observed: join path, `Receive`, in-game traffic. Next: two instances.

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
