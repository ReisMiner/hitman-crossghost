# CrossGhost

CrossGhost is a [ZHMModSDK](https://github.com/OrfeasZ/ZHMModSDK) mod that lets players on Epic Games and Steam play HITMAN 3 Ghost Mode together. Two Epic players or two Steam players can also play with it. Every map of the [Ghost Mode](https://www.nexusmods.com/hitman3/mods/260) mod is supported. The mod connects the game to a [CrossGhost server](https://github.com/ReisMiner/hitman-crossghost-server). Players host and join with five digit room codes, so nobody has to forward ports. These instructions are also on https://hitmanghost.ramon.cc.

## Installation

Below are the complete steps you need to follow to install the CrossGhost multiplayer mod to enable GhostMode. Follow them carefully!

### Downloads

Download everything listed here in the latest version:
- [ZHMModSDK (choose ZHMModSDK-Release.zip)](https://github.com/OrfeasZ/ZHMModSDK/releases/latest)
- [Simple Mod Framework](https://github.com/atampy25/simple-mod-framework/releases/latest)
- [CrossGhost Client DLL](https://github.com/ReisMiner/hitman-crossghost/releases/latest)
- [Ghost Mode Mod](https://www.nexusmods.com/hitman3/mods/260)

### Setup

1. Install the ZHMModSDK by copying the contents of the only folder inside the zip to the `Retail` folder in the Hitman Installation directory
   - **Epic Games** default location: `C:\Program Files\Epic Games\HITMAN3\`
   - **Steam** default location: `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3`
2. Copy the `CrossGhost.dll` file inside the `mods` folder in the `Retail` directory
3. Install Simple Mod Framework by creating a folder in the Hitman installation folder called `Simple Mod Framework` and extracting the zip contents from the SMF download inside this folder.
4. Run the `Mod manager.cmd` file, go to the enable/disable mods tab, select the GhostMode Assets zip you downloaded and enable and deploy it. Deployment of the mod might take a few minutes.
5. Run Hitman and open the ZHMModSDK interface with `~` or `^` and toggle the `CrossGhost` Mod on in the Mods Panel.
6. Then you are on the "logging in" screen where you need to press enter again.
7. After that, you're ready to host or join a game!

## Usage

Following Steps assume the mod is loaded and you see the Ghost Mode button in the main menu. Furthermore, both players must be connected to the **same** server.

### Hosting a Lobby

1. Select the Ghost Mode button in the game's main menu.
2. Select "Invite Player" and choose a map to play on
3. When in the waiting for players screen, open the ZHMModSDK interface and click "host" in the CrossGhost mod panel (you might need to toggle it at the top bar).
4. Send the lobby code to your friend and wait for him to join.
5. Click Ready once you see the 2nd player in the lobby.
6. Good Luck in your match!

### Joining a Lobby

1. In the main menu, open the ZHMModSDK interface and show the panel of the CrossGhost mod. You might need to toggle it at the top bar.
2. Enter the code from your friend in the text field.
3. Click join and once in the lobby press ready.
4. Good Luck in your match!

### Server Switching / Disabling enabling the mod

Both players need to be on the same server. I suggest you choose the one that's closest to you, or the one from HITMAPS, if you want other game modes like roulette too!

To switch the server do the following:
1. **In the main menu**, open the ZHMModSDK interface and show the panel of the CrossGhost mod.
2. Open the settings drop down.
3. Choose the server you want to switch to and click apply.
4. You're now logged out and need to log back in by accepting the popup and then pressing enter in the start screen again.

For enabling and disabling, toggle the mod in the ZHMModSDK interface whilst **in the main menu** of the game.

### Limitations

- When all targets are killed but no player reached 5 points, the match will softlock and needs to be restarted manually.
- Changing servers or enabling/disabling the CrossGhost mode while **not** in the main menu will cause the game to behave strangely. In that case it's best to restart the game.

## Add a server

The servers offered in Settings are listed in `src/backend/servers.h`. To add one, add a line like this to `kServers`:

```cpp
ServerOption{"asia", "Asia", "https://ghost.example.com"},
```

The first value is the id that is saved in `crossghost.ini`. It must be unique and should never change, or players lose their choice. The second value is the region shown in the menu, and the third is the server origin. The menu shows it as `Asia - ghost.example.com`. The origin must be exactly the same as the `PUBLIC_ORIGIN` of that server, including the scheme and port, and it must not have a path. Otherwise Host fails with a configuration mismatch. The server must also answer on that scheme directly. The room client does not follow redirects, so an HTTP origin breaks if the proxy redirects to HTTPS. `kDefaultServer` is the index used when a player has not picked a server yet. The origin of the EU entry comes from the CMake option `GHOST_PUBLIC_ORIGIN`. After the change, build and release a new DLL. Players only see the new server after they update.

## Build

You need Visual Studio 2022 with the C++ tools, CMake 3.20 or newer, Git, PowerShell 7 and Node.js 20 or newer for the room tunnel test.

```powershell
./scripts/fetch-deps.ps1     # once, downloads ZHMModSDK 4.2.1 and DirectX-Headers
./build.ps1                  # builds and copies the DLL to dist/CrossGhost.dll
ctest --test-dir build -C Release --output-on-failure
```

Use `./build.ps1 -NoPublish` to only build into `build/Release`. Close HITMAN before running the tests. The room tunnel test needs a checkout of the server next to this folder in `../localghost`, or you can set `GHOST_LOCALGHOST_DIR`. To install your own build, close the game and run `./scripts/install.ps1 -GameRoot '<game folder>'`. It copies the DLL, backs up older versions and enables CrossGhost in `mods.ini`. Run it as administrator when the game is in Program Files.

On Linux you can cross compile the same DLL with clang-cl and the MSVC libraries from [xwin](https://github.com/Jake-Shadle/xwin). Run `bash scripts/fetch-deps.sh` and then `bash scripts/build-linux.sh`. This needs clang and lld 19 or newer, CMake, Ninja, Git, unzip and Wine for the tests.

Every merge into `main` starts `.forgejo/workflows/release.yml`. It builds the DLL, runs the tests under Wine and publishes a release. Each release raises the minor version of the newest `vX.Y` tag, so `v1.4` becomes `v1.5`, and that version is built into the DLL for the update check. For a build by hand, pass `-Version v1.5` or tag the commit first. A build without a version never checks for updates.

## After a game update

All game addresses are in `src/epic/epic_offsets.h` and `src/steam/steam_offsets.h`. A test fails if an address is added anywhere else. The server does not check the game version, so only these two files need to change. After a game update, find the new values and check both files against the installed games without starting them:

```powershell
python scripts/verify-game-build.py --epic '<Epic>\Retail\HITMAN3.exe' --steam '<Steam>\Retail\HITMAN3.exe'
```
