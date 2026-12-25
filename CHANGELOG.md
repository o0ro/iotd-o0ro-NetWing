# NetWing – Changelog


## 0.17 (2026-12-25)
- Terrain spells work for every player: Rise, Canyon, Wasteland, Crater, Big Crater, Ridge, Ravine, Earth Wave, Volcano, Column, Heaven Rage, Stamp and Raise Geysers now change the terrain in all games of the session (the game created their effect as "local only"). Damage is still dealt only by the caster. Switch SYNC TERRAIN SPELLS in the command centre, `[Game] SyncTerrain` in `netwing.ini` (default on). Every player needs NetWing 0.17; with an older version a Volcano of another player throws its rocks twice.

## 0.16 (2026-12-25)
- Shared crystals: a red, green or blue crystal picked up by one player now counts for every player in the session (the game credits only the dragon that took it). Spell scrolls stay with the finder. Switch SHARE CRYSTALS in the command centre, `[Game] ShareCrystals` in `netwing.ini` (default on). Every player needs NetWing 0.16; older versions ignore the message.

## 0.15 (2026-12-02)
- Several games on one PC: if netwing.log is in use, the log goes to netwing-2.log or netwing-3.log.

## 0.14 (2026-12-02)
- EmberSight single mode (`[Overlay] Mode=0` in `embersight.ini`): `[Overlay] MenuKey` (default F6) opens and closes the command centre window. In hub mode nothing changes.

## 0.13 (2026-12-01)
- Command centre is the NETWING window of the EmberSight hub (Insert): session status, switches for status display and event log. The status display (role, ping, event log) stays on screen in a session; `[Overlay] MenuKey` removed.

## 0.12 (2026-12-01)
- The panel uses EmberSight (`embersight.dll`, export `ES_Register`, header `src/embersight.h`) instead of dragon_gfx: works without the graphics mod; position in `embersight-mod\embersight.ini` [Panels]. Without EmberSight there is no panel.

## 0.11 (2026-12-01)
- The panel now uses the generic panel interface of dragon_gfx.dll 1.01 (DG_Register): same look, position stored by dragon_gfx ([Panels] in dragon_gfx.ini). EVENT LOG is a switch in the command centre (Insert). Exports NetWing_Overlay/NetWing_Ui removed; with dragon_gfx older than 1.01 there is no panel.

## 0.10 (2026-12-01)
- Command centre, step 1: Insert ([Overlay] MenuKey) turns on the mouse for the NetWing panel (dragon_gfx.dll 0.99+). Drag the header to move it (saved as [Overlay] X/Y), LOG toggles the event log, X closes. New export NetWing_Ui.

## 0.9 (2026-12-01)
- The map can be opened in a network game ([Game] Map=1).

## 0.8 (2026-12-01)
- Ready no longer depends on [Debug] TraceNet; TraceNet and TraceGame are off by default (diagnostics only).
- Event log names the sending player ("SPIELER 2 ...") instead of the dragon colour: all player dragons use host ids, so the old filter dropped every action.
## 0.7 (2026-12-01)
- Event log key is now Delete (Page Down belongs to the dragon_gfx free camera). Own dragon no longer appears in the event log. Diagnostics: [Debug] TraceGame logs the fields of the first action messages.

## 0.6 (2026-12-01)
- Overlay: role, ping (twice a second) and an event log of the other dragon (breath, spells, hits, defeat, area change, join/leave), drawn by dragon_gfx.dll 0.98+. Event log toggles with Page Down ([Overlay] in netwing.ini).

## 0.5 (2026-12-01)
- Workaround: the client also sends "ready" as its own DirectPlay message; the host stores it and feeds it into the lobby list (DirectPlay never reported the client info update to the game).

## 0.4 (2026-12-01)
- Diagnostics: logs DirectPlay connection statistics every 2 s (round trip, sent/retried/dropped/received packets, send queue) on host and client.

## 0.3 (2026-12-01)
- Diagnostics: logs every DirectPlay message on host and client (INI [Debug] TraceNet) and dumps a message handler that hangs longer than 2 s.

## 0.2.1 (2026-12-01)
- Fix: wrong original-byte check made v0.2 skip the SetClientInfo replacement (prologue is 83 EC 38 33 C0).

## 0.2 (2026-12-01)
- Fix: "Ready" now reaches the host. The game's SetClientInfo sender is replaced; name and ready flag are kept in static buffers while the async call is in flight (v0.1 sent stack data).

## 0.1.1 (2026-12-01)
- The DLL now creates the netwing-mod folder itself, so a log is written even on a fresh copy without that folder.

## 0.1 (2026-12-01)
- First version: loads via the EXE import MSVFW32.dll (renamed in place to netwing.dll), forwards ordinal 2 to the real msvfw32.dll.
- Revives the game's built-in DirectPlay 8 co-op layer (hidden menu: Shift+Ctrl+click "Tutorial").
- Fix: client freeze on "Ready" (SetClientInfo made asynchronous).
- Fix: client freeze on kick/disconnect (receive buffers returned first, Close in a worker thread).
- Watchdog: logs main thread registers and stack return addresses if the game hangs.
