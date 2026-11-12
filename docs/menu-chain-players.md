# Menu to gameplay per-player settings (chain token "P")

The menu ELF hands each local player's front-end settings to the gameplay ELF
as one extra LoadExecPS2 argv token, `argv[12]` (argc is now 13).

## Token layout

`P` followed by 8 hex digits per player, players compacted to local index
0..n-1 (n = session player count, max 4): 33 characters for four players,
34 bytes with the terminator. Per player, four bytes:

| byte | bits |
|------|------|
| b0 | color (0..17, bits 0-4) / team (bit 5, 0 red 1 blue) / invert_look (bit 6) / vibration_disabled (bit 7) |
| b1 | button_preset (0..4, bits 0-2) / joystick_preset (0..3, bits 3-4) / invert_flight (bit 5) / auto_center (bit 6) |
| b2 | look_sensitivity (1..10, default 3) |
| b3 | 0x80 present marker |

Out-of-range values are clamped on parse (colour > 17 -> 0, sensitivity 0 or
> 10 -> 3, button preset > 4 -> 4). A malformed token parses as "no players"
and the guest keeps CE's default profiles.

## Where each side lives

- Format/parse and `hcu_chain_player_cfg`: `submodules/halo-ce-universal/source/game/hcu_chain_players.h`
  (header-only, like `hcu_chain_variant.h`, so the menu ELF, the guest and the
  host test share one copy). Test: `tests/test_hcu_chain_players.py`.
- Menu side: `src/stream/hcu_main.c` `hcu_chain_to_gameplay` builds the token
  from `hcu_main_menu_selected_players()`. `hcu_main.c` carries a weak default
  (session player count, default settings); `src/stream/hcu_main_menu.c` is to
  define the strong symbol. The chain-load log line gains `player-cfg=<token>`.
- Guest capture: `hcu_chain_capture_args` (`src/stream/hcu_main.c`) fills
  `hcu_chain_players_cfg[4]` / `hcu_chain_players_count`, defined in
  `source/main/main.c` and rooted in `tools/hcu_ps2_closure.py`.
- Apply: `hcu_apply_chain_profiles()` in `source/main/main.c`, right after
  `hcu_apply_chain_rules` and before `main_setup_connection`. Per player it
  builds a `struct player_profile` and calls
  `player_ui_set_active_player_profile(i, NONE, &profile)`, which runs
  `set_local_player_controls_from_player_profile` (button/joystick presets,
  sensitivity, invert look, flight-stick invert).
- Colour/team: `game_engine_player_added` (`source/game/game_engine.c`) reads
  `hcu_chain_player_color/team(local_player_index)` (strong in main.c, weak
  NONE default in game_engine.c) and sets `network_player_data.primary_color_index`;
  team index is only overridden when the variant has teams.

## Limits and not wired

- Vibration: carried and stored in the profile, but the PS2 port has no rumble driver.
- Colour is used only in free-for-all; team games force red/blue as before.
- Team games use the configured team (0/1) for local players, so a menu that
  leaves everyone on team 0 puts all local players on red.
- `autocenter` is stored in the profile; CE's control mapping does not read it.
- Verified on PCSX2 (2026-11-12, Blood Gulch, one player): a profile edited in SETTINGS (colour index 2, invert look, sensitivity 10)
  produced `player-cfg=P42000a80`, `chain-profiles applied=1` and, in play, an inverted right stick (stick up looked down) at
  the sensitivity-10 rate (about 78 degrees in 0.6 s). The SOUTHPAW thumbstick preset was also verified (`player-cfg=P42080a80`: holding the right stick up moved the player
  forward instead of pitching the view). Armour colour, the button preset and flight invert were not exercised.
- Caveat for guests built this way (`tools/build_guest_from_ce_head.sh`: submodule HEAD + the four staged pre-merge `port/ps2` files + the
  patch): they also compile the parent's current working tree, which is newer than the shipped ELFs of 2026-11-11 16:53 (the lwIP link code adds
  about 1 MB, and several `src/stream` files changed after that build). A four-player Blood Gulch on such a guest drew three viewports and no
  HUD with texture-cache defers, where the shipped guest drew four viewports with HUD, so they are not a drop-in replacement. They are good for
  checking the profile hand-off (the one-, two- and four-player token and `chain-profiles applied=N` checks above ran on them). The shipped ELFs
  stay in `build/c3/<map>/` and do not apply profiles; the first HEAD+patch builds are in `~/.cache/hbtmp/headpatch-elfs/`. Shipping profile
  application needs a guest built from one coherent tree, i.e. after the submodule merge is resolved.
- Building the guest while `submodules/halo-ce-universal` is mid-merge: `tools/build_guest_from_ce_head.sh <map>` relinks from the
  submodule HEAD plus `patches/halo-ce-universal-chain-players.patch` through a private bind mount. The merged working tree
  itself links but halts about 11 seconds into a match (the upstream tag/bsp/script/text validators need a PS2 adaptation).

## Merged-source guest, four pads (2026-11-12)

Blood Gulch relinked from the merged halo-ce-universal tree (see `MCC_INACTIVE_STUBS` in `tools/hcu_ps2_link.py`):
one pad boots to a rendered match with HUD at 30 FPS and `chain-profiles applied=1`. Four pads log
`chain-profiles applied=4`, `local-players=4` and `c3-first-view-active` for views 0-3, and the match runs (the weapon
poses change between shots, about 12 FPS), but the fourth viewport is black from the start and no viewport shows a HUD.
The texture cache thrashes (`[tex] defers: ... victim/run 101009`).

Two pads on the merged guest work: both viewports draw with a HUD and radar, `chain-profiles applied=2`, about 20 FPS. So the
black viewport and missing HUD appear only at four players.

The pre-merge shipped guest drew all four viewports in the earlier four-pad run (docs/menu-frontend-retail.md). One
attempt on it today went back to the title menu after `chain-load ... players=4` with no halt line, which was not
repeated or diagnosed, so it is not evidence either way. Both of my private builds (head+patch and merged) used the
parent's current uncommitted `src/stream` files, which postdate the shipped ELF (Nov 11 16:53); the shipped ELF cannot be
rebuilt for comparison, and the parent's HEAD `src/stream` does not compile on its own (`textured` undeclared in
`hcu_render_objects.c`, a type error in `hcu_main.c`), so the cause (merge, the parent's in-progress render work, or
cache budget for four views) is not isolated.

Pad keys in the PCSX2 harness (multitap on): Cross = K (pad 1), slash (pad 2), semicolon (pad 3), equal (pad 4).
