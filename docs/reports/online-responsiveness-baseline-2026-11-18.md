# Online responsiveness: baseline (2026-11-18)

Step 0 of the online responsiveness plan (measure first; see `reports/PS2 OpenCE proxy responsiveness.md` for the
diagnosis this checks). Every later step is compared against these numbers.

## How it was measured

`tools/online_scenario.py --iso <telemetry ISO> --name baseline-5` (run `/home/ai/.cache/ps2-telemetry-runs/baseline-5`).

Everything ran on one PC:
- an OpenCE v44 host on Blood Gulch slayer;
- a second OpenCE client playing the engine's scripted `bot:7` input (it walks and strafes in circles, jumps and fires), which is the remote player;
- the console's companion, with `HALO_PS2_LINK_STATS` and `HALO_PS2_LINK_DIRECT_ONLY`;
- PCSX2 with the frame limiter on, using DEV9 Sockets.

The console ran a telemetry build that takes its address by DHCP, `/home/ai/.cache/HALO_PS2_telemetry_pcsx2.iso`. The static-IP build cannot reach a link server that is not its gateway through PCSX2's network. The pad script ran three phases of about 65 s each: run, strafe and jump, then fire.

**Limits:**
- PCSX2 is not the console, and the link is loopback, so this measures the protocol's schedule and the console's processing cost, not wire behaviour.
- Nagle and delayed-ACK stalls cannot show on loopback.
- Real hardware on a LAN has to be measured separately.

## Results (6,142 frames, 205 s, 29.9 FPS)

| Stream | Interval p50 | p95 | p99 | max |
|---|---|---|---|---|
| Player table (OBJECTS) | 100 ms | 133 ms | 134 ms | 190 ms |
| Self (the console's own pose and health) | 100 ms | 134 ms | 134 ms | 178 ms |
| World objects | 300 ms | 334 ms | 335 ms | 378 ms |

- **Send schedule:** confirmed. Players and self go every 100 ms, the world list every 300 ms, as the report says. The p95 of 133 ms is one console frame of quantisation.
- **Integrity:** no loss or reordering. There were 0 H6 sequence skips, 0 reorders, 0 refused tables, 0 blocked or dropped sends, and 0 holds. The companion reported 0 buffer-full drops and 0 incoming-queue drops.
- **Bandwidth:** about 81 kbit/s to the console, and about 9 KB/s from the companion.
- **Local correction (the "yank"):** happens on every self packet (10 per second).
  - The player-table row written onto the unit moves it up to 202 mm.
  - The blend after that moves it a median 10 mm, p95 42 mm, p99 58 mm, max 71 mm.
  - There were 0 snaps.
- **Link processing cost on the console** (socket pump plus the online tick):
  - median 0.1 ms per frame;
  - p95 1.8 ms and p99 2.1 ms on frames where tables arrive;
  - max 8.0 ms (11.3 ms in the earlier run, baseline-4).
- **Console controls at the companion:** in play, the newest control is a median 35 ms old, which is one console frame. The applied tick advances 30 per second.
  - In the 9 seconds after the join, controls stopped for up to 4.4 s and the dead-man zeroed the input.
  - That is the join hand-off, not play.
- **Long frames:** 147 frames ran over 34.5 ms and 40 over 36 ms. Every one of the 40 is local work (39) or unclear (1); none is link cost. The worst, 100–140 ms in baseline-4, are object drawing plus disc reads during firing and explosions.

## What this settles for the plan

1. **The "flooding stalls the console" comment is real in cost terms.** Parsing a table already costs about 2 ms at p99. Sending every tick at today's cost would put about 2 ms on most frames and fail the step 3 gate (under 1.0 ms p99). So step 3 has to reduce the parse and apply cost first, or send by distance tiers.
2. **The yank is two corrections.** The row write is up to 20 cm and the blend up to 7 cm, ten times a second. Step 1's pass line is a running correction median under 20 mm with the row write gone.
3. **Network trouble and local hitches are now separated.** The hitches in this run are all local (disc and object drawing). No stream ever held.
4. **Nagle cannot be judged here.** Step 2 (`TCP_NODELAY`) needs a run with the console on a real network, either PCSX2 against a companion on another machine or the console itself, to show an effect.

## Results by step (same scenario, PCSX2, one PC)

| Run | Change | Correction p50 / p95 / max | Player table interval p95 | Link cost p99 | FPS | Holds |
|---|---|---|---|---|---|---|
| baseline-5 | none | 10 / 42 / 71 mm | 133 ms | 2.1 ms | 29.9 | 0 |
| step1-1 | no row write; repeated ticks skip the blend; replaced controls keep their buttons; SELF pairs the pose with its tick (patch 0019) | **0 / 0 / 62 mm** | 133 ms | 2.2 ms | 29.9 | 0 |
| step2-1 | `TCP_NODELAY` on both ends (patch 0020) | 0 / 0 / 47 mm | 104 ms | 2.1 ms | 29.9 | 0 |

- **Step 1 passes:** median under 20 mm and 0 snaps.
- **The row write was hiding real disagreement.** The player-table row now differs from the local unit by up to 356 mm, which shows how far the companion's view-time pose lags the console's.
- **Step 2 does no harm on loopback.** Whether it helps has to be judged on a real network.

## Link cost (step 3 gate: under 1.0 ms p99 per frame)

| Run | Change | Link cost p95 / p99 | Online tick p99 |
|---|---|---|---|
| step2-1 | none | 1.8 / 2.1 ms | 1.77 ms |
| cost-fix-1 | remote sounds 4 a tick, same sound within 2 m once; cached damage tags | **0.8 / 1.1 ms** | **0.53 ms** |

- **Where the cost was:** the per-part probe (`online-cost` in the log) showed that starting remote sounds cost about 150 µs each. While the console fired, the host sent its rounds' impacts back at up to 12 a tick. The console already plays those impacts itself, so they are double-played, which is step 4's problem.
- **What remains:** about 0.7 ms of the console's lwIP for each TCP segment received. With `TCP_NODELAY`, the companion wrote each packet as its own segment. Patch 0021 now writes a frame's packets once; its run (`onewrite-1`) was stopped before a result and still has to be measured.
- **Step 3 consequence:** at about 0.7 ms per segment, sending every tick costs that on every frame. A higher rate needs one write per send, and probably every second tick.

## Steps 3 to 6 (PCSX2, one PC)

| Run | Change | Result |
|---|---|---|
| onewrite-2 | patch 0021: a frame's packets in one write | link cost p99 1.1 → 1.0 ms; service p99 1.03 → 1.01 ms. Little effect, no harm |
| step3-2, crumbs, bisects | link v3, 15 Hz players and self (patch 0022) | **every match froze about 3 frames in** (see below) |
| bisect-10hz | the same console code, companion at 10 Hz | ran the whole match; 29.9 FPS |
| step346-3 | steps 3, 4 and 6 at 10 Hz (patches 0023–0025, engine rebuilt) | see the next list |

**step346-3 in detail:**
- **Remote smoothness (step 3):** the nearest remote player's drawn place has a second difference p99 of **14 mm**, against **220 mm** for the latest table: 6%, passing the "under 25%" line. Remotes were held 0 ticks and carried on 1. FPS 29.8, link cost p99 1.0 ms, no stream holds.
- **Own-impact echoes (step 4):** the console dropped 12 host echoes of its own rounds' impacts. Its own projectiles are no longer in the world rows.
- **Hit timing (step 6):** the host logged no refused hit reports. In this scenario the console fires straight ahead rather than at the bot, so only a human match can show whether hits land where they were aimed.

**The 15 Hz freeze:**
- **Breadcrumbs:** the online frame finishes, and then the main loop never starts another. About 20 s later PCSX2 logs `Cdvd Time Out 15000(msec)`. Every frozen run has that timeout and no completed run does.
- **Bisects:** restoring the old proxy blend froze too, and so did drawing the raw rows. Only the 10 Hz rate removed it.
- **Reading:** the IOP stalls a disc read when 15 Hz link traffic coincides with match-start streaming.
- **Status:** the default is 10 Hz (patch 0023); `HALO_PS2_LINK_SNAPSHOT_HZ=15` remains for a hardware test. Whether hardware also stalls is open.
- **Why the delay is 4 ticks:** remotes are drawn one 10 Hz interval (3 ticks) plus one tick of jitter behind the newest table, about 133 ms.

**Step 5 (datagram pose stream): not built, by its own condition.** The plan made it conditional on head-of-line stalls showing up after steps 2 and 3. Every run here had 0 sequence gaps, 0 reorders and 0 blocked sends. Stream holds were 0 apart from one late table in one run. Loopback cannot show wire loss, though, so this has to be judged again on a real network with `tools/online_scenario.py` before UDP is ruled out for good.

## Pass criteria checked in the scenario (2026-11-18, after the release build)

**Step 2: inter-arrival p99 within 5 ms of the send period.** The console's telemetry sees an arrival only at its next 33 ms frame, so its 133 ms p95 is quantisation. Measured where packets reach the console's network adapter instead (PCSX2's DEV9 log, deliveries under 1 ms apart grouped as one send):

| Run | Snapshot deliveries | p50 | p95 | p99 | max |
|---|---|---|---|---|---|
| baseline-5 (before `TCP_NODELAY`) | 1,437 | 100.2 ms | 301.1 ms | 302.2 ms | 820.6 ms |
| step2-1 (`TCP_NODELAY`) | 2,431 | 100.1 ms | 100.8 ms | **101.4 ms** | 118.1 ms |
| step346-3 (steps 3, 4, 6) | 2,535 | 99.9 ms | 100.6 ms | **101.1 ms** | 200.0 ms |

- **Step 2 passes:** p99 is 101 ms against the 100 ms period.
- **What Nagle was doing:** before `TCP_NODELAY`, every third send waited for the world packet and arrived 300 ms after the previous one. That is the "every 300 ms" stutter. Loopback did show it, which the earlier note doubted.

**Step 1: jumps and jumps in position.**
- **Jumps:** all 28 jump presses of the strafe-jump phase reached the companion as jump controls (step346-3, `HALO_PS2_LINK_LOG_CONTROL` against `pad.jsonl`).
- **Position:** the only remaining link-made movement of the local unit is the self correction: p50 0, p95 9 mm, max 126 mm, 0 snaps.

**Step 4: one rocket a shot.** With patch 0024 the companion left the console's own projectiles out 14 times in aim-after and sent none. With `HALO_PS2_LINK_KEEP_OWN_PROJECTILES` (the old behaviour) it sent them 6 times within the nearest set, each of which the console drew a second time.

**Step 6: hits judged on the server.** The target is a still split-screen player on the host (`HALO_NETWORK_TEST_SPLIT`). The host gives the console's player a sniper rifle (`HALO_NETWORK_TEST_GIVE_WEAPON`) and places the targets (`HALO_NETWORK_TEST_TARGET`). The console's test aim (telemetry builds, L2) fires at where it draws the target.
- **split4-before:** the console spawned 10 wu from a host player and killed it: shields to 0, health 0.65, then a kill. The server logged 2 client hits dealt, 0 refused.
- **split5-after:** with the target placed 12 wu away, the round took its shields to 0 and health to 0.65 on the server. The server logged 1 hit dealt, 0 refused, and the shields recharged.
- **No hit was refused**, with or without the look-back.
- **The before/after hit rate was not measured to a conclusion:**
  - split4's two runs had different spawns.
  - split5-before was stopped by the system for low memory.
  - In split5, the host's own player, placed 24 wu along −x, died every 14 s, probably inside terrain.
  - The look-back matters only for a moving target, and this target stood still.
- **A further limit:** the companion is only a client, and the host undoes inventory changes it makes. That is why the weapon is given on the host.

## Step 6 conclusion (closed without a before/after hit rate)

**Patch 0025 does not decide hits.**
- What it widens is the host's double check: how far back the host looks to validate a hit the companion reports.
- The companion decides a hit against its own current view of the target, not the place the console drew it, about 133 ms in the past.
- So 0025 can turn a refused hit into an accepted one, but it cannot make a shot at the drawn target land.

**No refusal was ever seen.** Every run, with and without the look-back, logged 0 refused hits: 3 accepted from the console's shots on the server's split-screen target. The failure 0025 guards against has not appeared on one PC, so a before/after rate would be 0 against 0.

**Status:** 0025 is harmless but unproven. It needs a real network, where latency is higher, to show any effect.

**Unaddressed: the need to lead a strafing player.** Remotes are drawn 133 ms behind. A shot aimed at the drawn place is judged against the companion's present view, so a fast strafer can be missed by up to about 0.3 wu.

**Closing that gap is a design decision, not a measurement:** the companion would have to judge the console's shots against the target's place at the console's view tick, rewinding its own collision.

**Test aids kept for later use:**
- **Host:**
  - `HALO_NETWORK_TEST_SPLIT` (a split-screen target);
  - `HALO_NETWORK_TEST_GIVE_WEAPON` (a client's inventory changes are undone by the host, so weapons are given on the host);
  - `HALO_NETWORK_TEST_TARGET`, `HALO_NETWORK_TEST_TARGET_STRAFE`.
- **Scenario:** `--phases aim --no-bot`.

**Known flaws of the rig:**
- the host's own placed player falls out of the map;
- the console still draws its old weapon, because it cannot make a host-given one.

## Step 1: per-frame jumps of the local unit, measured (run `step1-jumps`)

Telemetry builds now check, each frame, how far the local unit moved beyond what its own velocity explains (`local_jump_check` in `hcu_online_runtime.c`, logged as `local-jump`).

- **Frames:** 6,000 (the run, strafe-jump and fire phases).
- **Over 50 mm:** 14 frames, and **all 14 fell on a frame with a link correction**. None is unexplained; the largest was 161 mm.
- **Teleports:** 2 over 2 m, which are the spawn and the respawn.
- **Jumps:** 28 of 28 presses reached the companion again.

**Step 1 passes:** there are no unexplained per-frame jumps. The remaining visible ones are the self-correction's (14 in 200 s, up to 16 cm); shrinking them is a tuning question for the correction blend.
