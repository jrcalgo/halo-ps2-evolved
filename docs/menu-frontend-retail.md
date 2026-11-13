# Retail front-end menus (2026-11-12)

Every front-end screen is drawn from the retail `ui.map` layout, replayed by `src/stream/hcu_menu_ui.c` from the build-time
package `menu_frontend.bin` (format: `docs/menu-frontend-package.md`, builder: `tools/hcu_frontend_layout.py`). Retail
assets are never tracked; the ISO build extracts them from the retail XISO.

| Area | Screens (`HCU_MENU_SCREEN_*`) | Code |
|---|---|---|
| Title, type, split join/profile, map, gametype, pregame | TITLE, MP_TYPE, SPLIT_JOIN, SPLIT_PROFILE_SELECT(ED), MAP_SELECT, GAMETYPE_SELECT, PREGAME | `hcu_menu_pages.c`, `hcu_main_menu.c` |
| Settings | PROFILE_SELECT/EDIT/NAME, CONTROLLER_OPTIONS, ADVANCED_CONTROLS, COLOR_SELECT, PROFILE_DELETE_CONFIRM, PROFILE_SAVING | `hcu_menu_settings.c` (state), `hcu_menu_settings_ui.c` (draw) |
| VIDEO & AUDIO | R1 on the profile picker; ADVANCED_CONTROLS layout with code-driven rows; SYSTEM.DAT only | `hcu_menu_settings.c` |
| Edit gametypes | MP_PROFILE_SELECT/EDIT/NAME, MP_RULES_*, MP_PLAYER/ITEM/INDICATOR_OPTIONS, MP_GAMETYPE_PICK, MP_DELETE_CONFIRM | `hcu_menu_gametypes.c`, `hcu_menu_gametypes_ui.c` |
| System link | LINK_JOIN, LINK_SERVER_LIST, LINK_PREGAME | `hcu_menu_link.c`, `hcu_online_menu.c` |
| Name entry | on-screen keyboard (retail uses the Xbox system keyboard, not in ui.map) | `hcu_menu_keyboard.c` |

Deliberately omitted (not available in this port): LOAD CAMPAIGN, GAME DEMOS, QUICK START, COOPERATIVE PLAY, Create Game on the
server list, the pregame DELAY GAME row.

## Storage (memory card, `/HALOPS2/`)

* `PROFILEn.DAT`: record v5 (`hcu_menu_settings.h`): name, colour 0-17, button preset 0-4, joystick preset 0-3, look
  sensitivity 1-10, invert look, vibration, invert flight, auto-centre, 16 saved gametypes. v2-v4 records load and migrate.
* `GTNAMES.DAT`: gametype names for every profile. `SYSTEM.DAT`: video/audio settings and the link address, never in a profile.
* libmc takes the PS2 open flags (`MENU_MC_*`), not newlib's `O_*`. Newlib's `O_RDONLY` is 0, which made every read fail with -5
  and every write create an empty file. Transfers must be a multiple of 16 bytes.
* Old records were whole structs: 4-byte aligned, so v4 is 644 bytes, v3 628 (verified against a real v3 card file).

## Gameplay hand-off

START GAME passes each joined player's profile through the chain argv token `P` (`docs/menu-chain-players.md`).

## Testing

Host: `pytest tests/test_hcu_menu_ui.py tests/test_hcu_main_menu.py tests/test_hcu_chain_players.py tests/test_hcu_frontend_layout.py
tests/test_hcu_menu_keyboard.py tests/test_hcu_online_menu.py tests/test_hcu_menu_gametypes.py`.
Emulator: build the menu ELF with `hcu_build_mp_guests.link_menu`, the ISO with `tools/build_hcu_opl_iso.py --elf ...`, run
PCSX2 headless with keys over xtest (Return = Start, K = Cross, L = Circle, J = Square, I = Triangle, E = R1). PCSX2 needs a
*formatted* memory card in `memcards/Mcd001.ps2` (an unformatted card logs `main-menu-memory-card-absent result=-2` and the
menu keeps session data only).

## Status (2026-11-12)

Verified on PCSX2 by screenshot: every screen listed above, profile v3 -> v5 migration and reload, `SYSTEM.DAT` (FOV reaches the
chain-load), saved gametype persistence, one-player START GAME with `player-cfg`, and in-play controls (see
`docs/menu-chain-players.md`). All 13 map guests were relinked with the profile hand-off.

Two-pad join (pads 1 and 2) verified: both panels join and select profiles, START GAME carries two `P` tokens (`player-cfg=P42000a8002000380`), the guest logs `chain-profiles applied=2`, and Blood Gulch runs in two-player split screen.

Pregame team switching verified up to the launch: in a CTF pregame Right on the D-pad flips Red Team to Blue Team, and the launch token's team bit follows (`P42...` to `P62...`); the match started as CTF with a different spawn view. The engine's team assignment itself was not independently confirmed (no scoreboard or armour check).

Joystick preset SOUTHPAW verified in play (right stick up moves forward).

Four-pad join verified with PCSX2's multitap enabled (`MultitapPort1 = true`; Pad1, Pad3, Pad4 and Pad5 are slots A-D): all four panels join and select, START GAME carries four tokens (`player-cfg=P42080a80020003800300038006000380`), and the guest logs `chain-profiles applied=4`, `local-players=4`. With the pre-merge shipped guest (which ignores the tokens) the same four-pad match draws all four viewports; an earlier head+patch guest drew only three, so that was an artifact of that build (see the caveat in `docs/menu-chain-players.md`).

Not verified: system link against a real server,
a saved gametype starting a match with the right rules, armour colour in play, the button preset.

Removed: the hand-drawn fallback pages and 5x7 text (`hcu_main_menu.c`), and the old map, game type, logo, button and multiplayer
(`HMUI`) atlas blocks from `menu_textures.bin` (about 1 MB smaller). The package is now ring inner/outer, planet, glyphs, space, stars,
galaxy, HD palettes, then the sky mesh, camera path and ring mesh (`tools/build_hcu_menu_assets.py`, `menu_load_textures`). Verified by
booting the rebuilt ISO: title, ring, planet, sky and the multiplayer screens render unchanged. An existing cached `menu_textures.bin`
has the old layout: rebuild it with `build_hcu_opl_iso.py --refresh-menu-assets`.

## PS2 wording and button glyphs (2026-11-12)

These are the only deliberate differences from the retail `ui.map` screens.

- **Button glyphs.** The retail A/B/X/Y pictures (`a_butn`, `b_butn`, `x_butn`, `y_butn`, and the `_sm` confirm-dialog
  pair) are replaced at draw time by the PS2 pad atlas cells: A = cross, B = circle, X = square, Y = triangle
  (`hcu_menu_ui_pad_button` in `src/stream/hcu_menu_ui.c`). The glyph is drawn in the retail picture's box.
- **Online.** `STRING_OVERRIDES` in `tools/hcu_frontend_layout.py` renames the type list row "SYSTEM LINK PLAY" to
  "ONLINE" and rewords its description to "Connect to online servers / with splitscreen up to / four players".
- **Match Browser.** The server list title is a retail picture (`header_found_games`). `render_header` draws
  "MATCH BROWSER" again with the retail `large_ui` font, scaled to the retail cap height and stretched so that
  "SYSTEM LINK GAMES" comes out as wide as the retail letters, in the retail blue with a soft navy shadow. The letters
  are a little heavier than the retail ones because the retail title uses a different face.

Verified by screenshot in PCSX2: type screen (ONLINE row and description), server list ("MATCH BROWSER", with
"THE DIRECTORY CLOSED THE LINK" because no directory server is reachable), split-screen join, profile picker
(triangle CREATE NEW, square DELETE, circle BACK, cross SELECT).

## Gameplay verification on PCSX2 (2026-11-12)

Checked on the merged guest with the v88 ISO:

- Thumbstick preset: SOUTHPAW made the left stick look, DEFAULT made it walk, in a match.
- Button preset: with BUTTON SETTINGS = SOUTHPAW (triggers swapped) R2 started a grenade throw and L2 fired the weapon.
- Player 2 (multitap slot 1B in PCSX2, `[Pad3]`) left stick turned the second split-screen view.
- Armour colour: Slayer uses the profile colour, team games use red or blue. The renderer tints the first-person hands (forearms are red in 2P Slayer; the log shows red then blue tints in 2P CTF). The held weapon is not tinted. Third-person bodies are not yet seen on screen.
- The Select Teams pregame screen gives player 1 Red Team and player 2 Blue Team, and the guest runs `engine=ctf teams=1`.
- Screens walked on the v88 ISO with retail art and no "packet full", upload failure or assert in the log: MULTIPLAYER type list (SPLIT SCREEN, ONLINE, EDIT GAMETYPES), split-screen profile join (four panels), VIDEO & AUDIO (R1 from the profile picker, 10 rows over pages), EDIT MULTIPLAYER GAMETYPE with the virtual keyboard, SELECT TEAMS pregame, and MATCH BROWSER. The browser shows "Looking for games..." and "THE DIRECTORY CLOSED THE LINK" because the emulator has no network and no directory server.

Not checked: online against a real server, four players (the fourth viewport stays black), the visor and trim mask of the tint.

## Per-screen texture pages (2026-11-12)

`tools/hcu_frontend_layout.py` computes each screen's resident page set and refuses to build a package when one exceeds `PAGE_BUDGET` (140 of the roughly 147 pages left beside the 3D background). Current worst cases: PREGAME 96, LINK_SERVER_LIST 75, MAP_SELECT 68, MP_PROFILE_SELECT 57, GAMETYPE_SELECT 55, COLOR_SELECT 52; every other screen is 50 or fewer. All 35 screens fit. On a PCSX2 card image holding a version 3 profile record the v88 menu logged `profile-loaded slot=1 version=3 bytes=628` and showed SPARTAN 1 with Controls: Default and both controller presets at DEFAULT (migrated). Profile record migration from v4 is also covered by `tests/hcu_main_menu_main.c`, which feeds real v4 records through the loader (name, colour, layout to preset mapping, sensitivity clamping, saved game types).

## Online on PCSX2 (2026-11-12)

`python3 tools/ps2_link_bridge.py --data-root <dir containing maps/>` starts the OpenCE companion on 0.0.0.0:6467; the PS2 menu connects to it (default host 192.168.1.224, editable with Triangle on the MATCH BROWSER page; PCSX2 needs DEV9 `EthApi = Sockets`). The companion serves one PS2 connection at a time. On a second companion at port 6468 (set in the menu with Triangle, Up, Right, Cross) the MATCH BROWSER listed a live public game ("12345", Derelict, Slayer, Team Game, 1/2, Joinable) with its map and gametype pictures. Selecting it answered "THAT GAME IS NO LONGER JOINABLE" because the host had gone. A desktop session earlier joined a Bloodgulch Slayer Pro game according to the companion log (load and resume). Playing a full online match was not seen on screen.

## Pregame start countdown

Retail's pregame has a "Game Start in: 0:NN" label and timer (`autostart_label`, `autostart_text` in `ui.map`;
A/Start run `net game speed start`). On the PS2 split-screen pregame, Cross (or Start) with at least one player starts a
visual 3 second countdown (`HCU_MAIN_MENU_START_COUNTDOWN_MS`) that shows the retail label and timer, ticks the cursor
sound each second, and launches the game at zero. Circle cancels it (and a second Circle leaves the pregame); teams can
still be swapped while it runs. The countdown is measured against the run loop's wall clock
(`hcu_main_menu_set_clock`). Verified on PCSX2: 0:03 then 0:01 on screen, then the Blood Gulch chain-load. The online
pregame and the retail X "delay start" button are not part of this.
