# CrossGhost

A [ZHMModSDK](https://github.com/OrfeasZ/ZHMModSDK) mod that lets an Epic players play HITMAN 3 Ghost Mode together with Steam players or other Epic players. Two steam gamers are of course also possible.
Every map of the [Ghost Mode](https://www.nexusmods.com/hitman3/mods/260) mod is supported.

## Installation and Usage for Gamers

For instructions visit: https://hitmanghost.ramon.cc

## How it works

```
host game (RakNet :30000) ⇄ host proxy (127.0.0.1:30001) ⇄ room client
    ⇄ CrossGhost server relay (UDP 30002) ⇄
room client (127.0.0.1:<random>) ⇄ guest game
```

1. **Backend.** At startup the DLL patches the game's backend configuration so
   both storefronts use the [CrossGhost server](https://git.ramon.cc/ramon/crossghost-server)
   (`src/backend/`).
2. **Hosting.** The game's "create lobby" request (EOS or Steam lobby) is
   rewritten to "local host", a plain RakNet lobby. The plugin records the
   lobby data the guest will need (map, game mode, host key, version) and
   serves it through the host proxy (`src/net/host_proxy.*`).
3. **Room.** Pressing **Host** creates a room on the server and shows its code.
   The room client (`src/net/room_client.*`) keeps an outbound UDP tunnel to
   the server's relay, so no inbound ports are needed.
4. **Joining.** The guest joins the room, fetches the host's lobby metadata
   through the tunnel (`src/net/metadata_fetcher.*`) and then drives the game's
   own join flow:
   - **Epic** (`src/epic/epic_guest.*`): queues a native "accept invite" and
     serves the metadata through a lobby-data provider.
   - **Steam** (`src/steam/`): fakes a Steam lobby and Steam P2P session
     (`steam_lobby_shim.*`) and dispatches a native invite to it.
5. **Leaving.** When either player leaves, the native RakNet disconnect is
   relayed before the room closes, so the other side leaves its lobby at once.

## Source layout

```
src/plugin_entry.cpp      SDK exports; picks the Epic or Steam implementation
src/game_build.*          Identifies the game build: known-builds table or scanner
src/scan/                 Offset scanner for game builds not in the table
src/backend/              Backend-origin patch (replaces the LocalGhost patcher)
src/common/               Memory access, vtable/IAT hooks, game strings, lobby layout
src/net/                  Room client, relay protocol, host proxy, metadata codec
src/epic/                 Epic hooks; epic_offsets.h has everything build-specific
src/steam/                Steam hooks and lobby shim; steam_offsets.h likewise
src/ui/room_panel.*       The "CrossGhost" SDK window shared by both builds
tools/scan_game_build.cpp CrossGhostScan.exe: runs the scanner on HITMAN3.exe files
tests/                    Codec/proxy, scanner, room tunnel and installer tests
scripts/                  Dependency download, game installation, offset verification
```

### Game builds

Everything that depends on the game build is in two files:
`src/epic/epic_offsets.h` and `src/steam/steam_offsets.h`. Each has an
`Offsets` struct (code and data addresses as RVAs, object field offsets,
vtable slots) and `kKnownBuilds`, a table of the builds whose offsets were
checked, keyed by the SHA-256 of `HITMAN3.exe`. Nothing else in `src/` holds an
address, and a test fails if one is added elsewhere.

At startup CrossGhost hashes the running `HITMAN3.exe`:

- A build in `kKnownBuilds` uses its table entry.
- Any other build is scanned (`src/scan/`, about 0.3 s): the storefront comes
  from the platform SDK the executable imports, vtables are found by their RTTI
  class names, and functions, globals, field offsets and slots by byte
  signatures around the game's own uses of them. Every signature must match
  exactly once (or all its matches must agree), values read in one place are
  checked against another where the game has one, and every field is checked
  for its kind. If anything is missing, CrossGhost stays off and its window
  lists what was not found. If the scan succeeds, CrossGhost runs and its window
  says that this game version was found by scanning and is untested.
- A few Epic fields have no signature (RakNet and replica internals,
  `uiContextSize`); the scan copies them from the newest table entry.
- Hook installation still refuses to run if a vtable slot does not contain the
  expected function.

After a game update, run the scanner on both executables (no game launch):

```powershell
build\Release\CrossGhostScan.exe '<Epic>\Retail\HITMAN3.exe' '<Steam>\Retail\HITMAN3.exe'
```

For a build not in the table it prints a `kKnownBuilds` entry. Once that
version works in game, append the entry to the header's table (newest last),
then check it independently of the scanner:

```powershell
python scripts/verify-game-build.py --epic '<Epic>\Retail\HITMAN3.exe' --steam '<Steam>\Retail\HITMAN3.exe'
```

`verify-game-build.py` picks the table entry by the executable's SHA-256 and
checks every field by its kind (RTTI class of each vtable, function starts,
data sections, hook slots, backend patch bytes, instruction operands). A few
Epic checks are bound to the reviewed 3.300.1 executable and fail for any
other hash until they are reviewed again. When the scanner cannot find
something in a new build, fix its signature in `src/scan/` and check that
`CrossGhostScan` still reproduces the table entries of the older executables
you have. ctest runs it on the games installed at the default Epic and Steam
paths (CMake options `GHOST_EPIC_GAME`, `GHOST_STEAM_GAME`).

The room service does not check the game version, so game updates need no
server change. It only checks the room protocol version (`kProtocol` in
`src/net/room_client.cpp`, `PROTOCOL` in the server's `ghostRooms/service.mjs`),
which changes only when the room protocol itself does.

## Build

Native Windows requirements: Visual Studio 2022 (x64 C++), CMake 3.20+, Git,
PowerShell 7, and Node.js 20+ for the room tunnel test.

```powershell
./scripts/fetch-deps.ps1          # once: ZHMModSDK 4.2.1 and DirectX-Headers
./build.ps1 -NoPublish            # build/Release/CrossGhost.dll
./build.ps1                       # also copies the DLL to dist/
ctest --test-dir build -C Release --output-on-failure
```

`-PublicOrigin` sets the default (EU) CrossGhost server compiled into the DLL
(default `https://hitmanghost.ramon.cc`). The servers offered in Settings are
listed in `src/backend/servers.h`. Close HITMAN before running the tests; they
bind UDP 30000. The `room-tunnel` test needs a [crossghost-server](https://git.ramon.cc/ramon/crossghost-server)
checkout next to this folder (`../localghost`, or set `GHOST_LOCALGHOST_DIR`).

### Building on Linux

The same MSVC-ABI DLL can be cross-compiled on Linux with clang-cl, lld-link
and the MSVC CRT/Windows SDK from [xwin](https://github.com/Jake-Shadle/xwin):

```bash
# once: unpack the CRT and Windows SDK (or set XWIN_ROOT)
xwin --accept-license --cache-dir /root/.xwin-cache splat --output /xwin

bash scripts/fetch-deps.sh
bash scripts/build-linux.sh        # dist/CrossGhost.dll
ctest --test-dir build-linux --output-on-failure
```

Requirements: clang/lld 19+, CMake 3.20+, Ninja, Git, unzip, and Wine for the
tests. `CONFIG`, `GHOST_PUBLIC_ORIGIN`, `BUILD_DIR` and `XWIN_ROOT` can be set as
environment variables. The `install-script` and `room-tunnel` tests need a
native Windows host, so only `relay-metadata` runs here.

## Releases

Merging to `main` runs `.forgejo/workflows/release.yml` on a `docker` runner in
`messense/cargo-xwin:0.23.1` (clang 19, lld, CMake, Ninja and Wine). It installs
the xwin MSVC CRT/Windows SDK, cross-builds `dist/CrossGhost.dll`, runs the
tests under Wine and publishes a `v0.<run_number>` release with the DLL
attached. The release notes are generated from the commits since the previous
release, including the merge request numbers referenced in their titles.

## Install

Install the same DLL on both PCs. ZHMModSDK 4.2.1 and Ghost Mode mod must
already be installed. Close HITMAN, then (elevated for Program Files):

```powershell
./scripts/install.ps1 -GameRoot 'C:\Program Files\Epic Games\HITMAN3'
./scripts/install.ps1 -GameRoot 'C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3'
```

The script copies `dist/CrossGhost.dll` into `Retail/mods`, backs up older
plugin DLLs (including the pre-rename `GhostCrossplay.dll`) and enables
`[CrossGhost]` in `Retail/mods.ini`.

## Use

- **Host:** open Ghost Mode and choose a map. In the **CrossGhost** SDK
  window press **Host** and share the room code.
- **Join:** open Ghost Mode, enter the code in the **CrossGhost** window
  and press **Join**.
- **Server:** open **Settings** at the bottom of the window, choose
  EU (`hitmanghost.ramon.cc`, the default) or US (`gm.hitmaps.com`) and press
  **Apply**. Both players must use the same server. The choice is saved in
  `Retail/mods/crossghost.ini`.
- **Switching without a restart:** the game reads its backend when it logs in.
  When the game is already logged in (CrossGhost enabled in the SDK mod list,
  or another server applied in Settings), CrossGhost waits until you are on the
  main menu with no room open, then logs the game out and in again to the new
  server, after emptying the game's cache of main menu layouts so the new
  server's tiles appear. Each server has its own profile, so the game then
  shows its "profile changed" message and returns to the start page. Host and Join are
  unavailable until it has finished.
- **Disabling:** CrossGhost restores IOI's backend. On the main menu it then
  logs the game out and in again to IOI the same way, with the same "profile
  changed" message. CrossGhost then stays loaded but inactive until the game
  exits (unloading it mid-session made the game freeze and close), so close
  the game before replacing `CrossGhost.dll`. Disabled during a mission, the
  game stays on the CrossGhost server until its next login.
- **Dynamic resources:** at login the game downloads a resource package from
  its backend and cannot swap it later in the same session. The CrossGhost
  servers only send an empty placeholder, so while CrossGhost is active the
  game skips that step and keeps IOI's package (or none, when the game started
  with CrossGhost). IOI's item data then still loads after switching back.

Do not run the Epic and Steam games on the same PC at the same time; both use
UDP 30000 and 30001.

## Upgrading from GhostCrossplay.dll

The plugin was renamed from `GhostCrossplay.dll` to `CrossGhost.dll`. Delete
`Retail/mods/GhostCrossplay.dll` (or run `scripts/install.ps1`, which backs it
up) so the old and new plugin never load together, then enable **CrossGhost**
in the ZHMModSDK mod list.
