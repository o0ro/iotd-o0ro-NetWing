# NetWing – Co-op multiplayer for The I of the Dragon

Multiplayer mod (`netwing.dll`) for **The I of the Dragon**. The game still contains an unfinished **co-op mode** over DirectPlay 8, with a hidden menu. NetWing fixes the freezes that made it unusable and adds a status display, so you can fly together with friends over LAN or VPN.

![NetWing](screenshots/banner.jpg)

> **Experimental.** Tested with up to 3 players (LAN and WireGuard VPN). Not everything is synchronized yet – see [Known limitations](#known-limitations).

## Contents
- [Requirements](#requirements) · [Installation](#installation)
- [Playing together](#playing-together) – [Start a session](#start-a-session) · [In game](#in-game)
- [Screenshots](#screenshots) – [Three players](#three-players) · [Two players](#two-players)
- [Command centre and status display](#command-centre-and-status-display)
- [Known limitations](#known-limitations)
- [Settings (netwing.ini)](#settings-netwingini)
- [Files](#files) · [How it is loaded](#how-it-is-loaded)
- [Build](#build) · [Changelog](#changelog) · [License](#license)

## Requirements
- **The I of the Dragon – English Steam version** on every PC. Other versions are not supported.
- **[o0ro Modpatcher](https://github.com/o0ro/iotd-o0ro-Modpatcher) – required for installation.** It patches the game EXE so the mod is loaded, and ships **EmberSight**, which draws the NetWing panels.
- **DirectPlay** (Windows feature): *Control Panel → Programs → Turn Windows features on or off → Legacy Components → DirectPlay*. Windows usually offers to install it the first time the multiplayer menu opens.
- All players need **the same mods enabled** (same EXE patches) – easiest is to copy the whole game folder.
- A network connection between the PCs: LAN, or a VPN such as WireGuard for internet play. The host must allow the game through its firewall.

## Installation
1. Extract the release ZIP (`netwing.dll`) into the game folder – on **every** PC.
2. Run the **o0ro Modpatcher** and enable **NetWing** (it makes the game load `netwing.dll` instead of `MSVFW32.dll`; EmberSight is enabled with it).
3. On the first start NetWing creates the folder `netwing-mod` with `netwing.log`. Without `netwing.ini` all fixes are on.

## Playing together

### Start a session
1. In the main menu hold **Shift + Ctrl** and click **Tutorial** – the hidden multiplayer menu opens.
2. **Host:** create a game. **Clients:** join with the host's IP address (LAN or VPN address).
3. Clients click **Ready**; the host starts the game. Clicking a client in the host's list marks it to be kicked at start.

<p align="center"><img src="screenshots/iotd_mp_menu.jpg" width="640" alt="Hidden multiplayer menu"><br><sub>The hidden multiplayer menu (host)</sub></p>

### In game
- All dragons are in the same area and see each other. Breath attacks, spells, kills, area changes and the time of day are synchronized; the host controls the world.
- The game locks some things in network games. NetWing unlocks the **map** (`[Game] Map=1`). Game speed and the pause menu stay locked (Esc = leave game).
- No quests and no saving in network games (game limitation).

## Screenshots

### Three players

| Three dragons in one area | Host and two clients together |
|---|---|
| ![](screenshots/iotd_mp_demo-10-three-dragons.jpg) | ![](screenshots/iotd_mp_proof-05.jpg) |

<details>
<summary>Lobby on all three PCs (large images – click to zoom in) · more in-game images</summary>

[![Lobby on three PCs](screenshots/iotd_mp_proof-00.jpg)](screenshots/iotd_mp_proof-00.jpg)

[![Lobby on three PCs](screenshots/iotd_mp_proof-01.jpg)](screenshots/iotd_mp_proof-01.jpg)

| | |
|---|---|
| ![](screenshots/iotd_mp_proof-02.jpg) | ![](screenshots/iotd_mp_proof-03.jpg) |
| ![](screenshots/iotd_mp_proof-04.jpg) | ![](screenshots/iotd_mp_proof-06.jpg) |
| ![](screenshots/iotd_mp_proof-07.jpg) | |

</details>

### Two players

| Flying together | A dragon defeated |
|---|---|
| ![](screenshots/iotd_mp_demo-03.jpg) | ![](screenshots/iotd_mp_demo-09-dragon-dead.jpg) |

<details>
<summary>More images · host left the game</summary>

| | |
|---|---|
| ![](screenshots/iotd_mp_demo-01.jpg) | ![](screenshots/iotd_mp_demo-02.jpg) |
| ![](screenshots/iotd_mp_demo-04.jpg) | ![](screenshots/iotd_mp_demo-06.jpg) |
| ![](screenshots/iotd_mp_demo-07.jpg) | ![](screenshots/iotd_mp_demo-08.jpg) |
| **Host left the game** (message on the client) | |
| ![](screenshots/iotd_mp_demo-05-disconnect.jpg) | |

</details>

## Command centre and status display
- **Status display** (top centre, during a session): your role (host / client), ping to the host and an event log of the other players (breath, spells, hits, defeats, area changes, join / leave). **Delete** toggles the event log.
- **Command centre** (**F6**, `[Overlay] MenuKey`): session status, switches for status display and event log. With the EmberSight hub (`Mode=1`) it is the NETWING window of the hub instead.
- Position, language and zoom are shared with the other mods (`embersight-mod/embersight.ini`).

**Status display** – host, client, client with `LOST` (packets that had to be resent or were dropped):

<p align="center">
<img src="screenshots/iotd_mp_status_host.png" width="420" alt="Status display, host"><br><br>
<img src="screenshots/iotd_mp_status_client.png" width="290" alt="Status display, client">&nbsp;&nbsp;
<img src="screenshots/iotd_mp_status_client-lost.png" width="420" alt="Status display, client with lost packets">
</p>

**Command centre** with status display and event log:

| Host | Client |
|---|---|
| ![](screenshots/iotd_mp_command-centre_host.png) | ![](screenshots/iotd_mp_command-centre_client.png) |

## Known limitations
- Terrain-changing spells (Rise, Canyon, Volcano, Earth Wave …) change the terrain for every player since 0.17, but their damage is dealt only on the caster's PC. Every player needs NetWing 0.17.
- The host cannot damage the clients (no friendly fire in co-op).
- Red, green and blue crystals count for every player since 0.16 (switch SHARE CRYSTALS); spell scrolls and other loot only go to the player who picks them up; XP is shared.
- After a defeat a player respawns at the start point.
- The [ROAR Trainer](https://github.com/o0ro/iotd-o0ro-ROAR-Trainer), [ScaleUp](https://github.com/o0ro/iotd-o0ro-ScaleUp) and [Dragon GFX](https://github.com/o0ro/iotd-o0ro-Dragon-GFX) change the game state only on the local PC. Their current versions lock the functions that would make the PCs drift apart (travel, time of day, game speed, spawn, enemy values …) while a network game runs.

## Settings (netwing.ini)
`netwing-mod/netwing.ini` (optional; missing values use the defaults):

| Section / key | Default | Meaning |
|---|---|---|
| `[General] Enabled` | 1 | 0 = load the DLL but apply no patches |
| `[Fixes] AsyncClientInfo` | 1 | Client "Ready" no longer freezes the game |
| `[Fixes] SafeDisconnect` | 1 | Disconnect / kick no longer freezes the game |
| `[Game] Map` | 1 | Map in network games |
| `[Game] ShareCrystals` | 1 | Crystals picked up by one player count for all (switch in the command centre) |
| `[Game] SyncTerrain` | 1 | Terrain spells change the terrain for all players (switch in the command centre) |
| `[Overlay] Show` | 1 | Status display |
| `[Overlay] EventLog` | 1 | Event log below the ping line |
| `[Overlay] EventKey` | 46 | Key for the event log (46 = Delete) |
| `[Overlay] MenuKey` | 117 | Key for the command centre (117 = F6) |
| `[Debug] Log` | 1 | Write `netwing.log` |
| `[Debug] Watchdog`, `WatchdogSeconds` | 1, 5 | Log the main thread if the game stops producing frames |
| `[Debug] TraceNet`, `TraceGame` | 0 | Log DirectPlay / game messages (diagnostics only) |

## Files
| File | Purpose |
|---|---|
| `netwing.dll` | The mod (game folder) |
| `netwing-mod/netwing.ini` | Settings (optional) |
| `netwing-mod/netwing.log` | Log – please attach it (from host and client) to bug reports. Several games on one PC write `netwing-2.log`, `netwing-3.log` |

### How it is loaded
`MSVFW32.dll` is not removed. The game uses only one function of it, which `netwing.dll` forwards to the real one:

```
Original:  TheIOfTheDragon.exe -> MSVFW32.dll
Modded:    TheIOfTheDragon.exe -> netwing.dll -> msvfw32.dll
```

All changes to the game are made in memory only, after checking the original bytes.

## Build

Requires LLVM (clang + lld) and a Bash shell (e.g. Git Bash):

```sh
cd src
MSYS_NO_PATHCONV=1 PATH="$PATH:/c/Program Files/LLVM/bin" sh build.sh
```

Output: `src/out/netwing.dll` → copy it into the game folder. `src/embersight.h` is a copy of the EmberSight header from the [Modpatcher](https://github.com/o0ro/iotd-o0ro-Modpatcher) repository.

## Changelog

See [CHANGELOG.md](CHANGELOG.md).

## License

© 2026 [**o0ro**](https://github.com/o0ro) – [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/)

- You may share and modify this work **with credit to [o0ro](https://github.com/o0ro)** and a link to this repository.
- **No commercial use.**
- Modified versions must use the same license.

"The I of the Dragon" and all game files belong to their respective owners. This repository contains no original game files.
