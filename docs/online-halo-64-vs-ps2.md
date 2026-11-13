# Online play: halo-64 (N64) compared with halo-ps2-evolved (PS2)

Sources: `submodules/halo-64/port/n64/docs/online/README.md`, `src/stream/hcu_link*.c`,
`src/stream/hcu_online_*.c`, `tools/ps2_link_bridge.py`,
`submodules/halo-ce-universal/port/linux/game/ps2_link_host.c` and
`port/linux/src/posix_ps2_link.c`. Read from the code and docs; halo-64 was not run.

## What they share

Both consoles are too small to run Halo's distributed netcode (every machine ticks the whole game at 30 Hz), so
neither is a peer of the session. A computer beside the console, the "Link", joins the real game and relays it.

- **Wire format.** H6 packets (magic `"H6"`, version 2, type, length, sequence, big-endian) wrapped in the UNFLoader USB
  datagram (datatype `0x48`). The PS2 reuses halo-64's framing and carries it over TCP.
- **Messages.** HELLO, INPUT, LIST, JOIN, LEAVE, CONTROL, NAME (console to Link); WELCOME, STATUS, GAMES, LOAD, OBJECTS,
  SCORES (Link to console). The game list carries a "kind" byte (LAN, CHUPA, OPENCE, CH-OCE).
- **Own unit.** The console plays its own unit locally and sends a CONTROL packet each tick (facing, throttle, trigger,
  weapon, grenade, zoom). The Link plays that control in the real game and its state corrects the console's unit. Health
  and shields are the Link's, so local damage is disabled. The PS2 does this in `hcu_online_predict.c` (snap above 3
  world units, blend smaller errors, tick history).

## Differences

| | halo-64 (N64) | halo-ps2-evolved (PS2) |
|---|---|---|
| Link software | Halo 64 Link, a headless ChupathingyCE build (`JackTulli/halo64-link`) with its own input, export, control and director code | A companion inside the `halo-ce-universal` Linux client (`ps2_link_host.c`), started by `tools/ps2_link_bridge.py` or the native `halo` binary |
| Games it can join | ChupathingyCE games, OpenCE games where the host speaks that protocol, and LAN | The OpenCE public lobby through the master server only. The ChupathingyCE list URL survives only in the legacy bridge. |
| Console to computer | Flashcart USB: SummerCart64 through a Python bridge, or ares with a patch | Ethernet: the PS2's DEV9 adapter, an on-console lwip stack, TCP to the PC (works in PCSX2 with the sockets backend). Default port 6467 (halo-64: 6466). |
| Other players | OBJECTS carries everything: model, tint, regions, bounding sphere, node transforms for players, vehicles, weapons and projectiles | OBJECTS is a table of up to 16 players: unit id, alive/local flags, team, position, yaw, health, shields. Each remote player is a clone of the local biped (`hcu_online_publish_remotes`). |
| Own-unit state | Inside FRAME | A separate SELF packet (type 72): tick, alive, in-vehicle flag, position, velocity, facing, health, shields |
| Effects, sound, HUD | EFFECTS, SOUNDS, DAMAGE, HUD and MESSAGE packets replay the Link's effects, announcer, damage direction, crosshair target names, goals, motion-sensor blips, kill feed | No such packets (`hcu_link.h` stops at SCORES). The PS2 runs its own HUD, effects and sound. |
| Menu | ONLINE screen: Z refresh, R name, A join, lobby listing | Match Browser on the retail `server_list_screen` layout, editable host and port, pregame with the start countdown |
| Hosting | Planned ("later") | Not implemented |
| Vehicles | Not driven by the N64 player (view is the Link's) | SELF carries an in-vehicle flag; vehicle play not checked |

The two that matter most:

1. **World fidelity.** halo-64 streams the full object list; the PS2 streams only players, so vehicles, dropped weapons and
   projectiles exist only in the PS2's own copy of the map.
2. **Wire numbering has diverged.** Type 72 is MESSAGE on halo-64 and SELF on the PS2, and 74 to 77 (EFFECTS, SOUNDS,
   DAMAGE, HUD) have no PS2 equivalent, so the two links are not interoperable.

## Status

halo-64: online works in ares against a simulated cart; a real SummerCart64 has not been tried (its own docs).
PS2: connection and Match Browser verified in PCSX2. No match has been seen played, because no joinable game was
listed (the companion log said "lobby has 49 games, 0 for this console").
