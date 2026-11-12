# PS2 repeated launch failure

Reported sequence: play a match, leave to the menu, play another match, leave,
then launch Blood Gulch. The last launch stopped at stage 8, result -1, in
`hcu_main.c:5064` of the R3 build. This is the selected profile-runtime
registration failure path. The CP0 values on this software failure screen may
be from earlier operations and do not identify a new CPU exception.

## Corrected file ownership

Gameplay opens its streaming audio bank before registering the profile runtime.
The source-map token array was zero-initialized, while the cleanup loop treated
every nonnegative token as owned. Its first cleanup therefore closed bridge
token zero even though it belonged to the audio bank. Opening the package could
then reuse that token, leaving audio with a stale token referring to the package.

Cleanup now visits only the successfully opened source-map prefix. It resets
that ownership count after closing. A failure partway through opening sources
releases the owned prefix without touching the bank. The regression harness
compiles these production functions and exercises repeated opens, double cleanup,
and failures at either source. Restoring the original loop reproduces an invalid
close of the bank's token.

This is a demonstrated ownership defect, but its connection to the reported
registration failure remains unconfirmed until the hardware sequence passes.
Both ELF transitions already reset the IOP; descriptor accumulation across those
resets has not been established as a cause.

## Corrected reset acceptance

Both menu-to-game and game-to-menu transitions previously ignored the return
value of `SifIopReset`. In PS2SDK `ee/kernel/src/iopcontrol.c`, a zero return means
`SifSetDma` did not queue the reset packet. Both transitions now share a helper
that retries until acceptance, waits for `SifIopSync`, and only then rebinds RPC
and loadfile. The host regression rejects any sync/rebind before acceptance and
exercises repeated rejected requests and delayed completion over 20 cycles.
The relation between a rejected reset and the reported failure still requires
hardware evidence; this change corrects the transition contract directly.

## Diagnostic codes in the candidate

| Result | Failing registration prerequisite |
| --- | --- |
| -201 | Residency span |
| -202 | Partition/image row mismatch |
| -203 | Package/source open or pinned size |
| -204 | Owner allocation |
| -205 | Metadata decompression |
| -206 | Successor residency split |
| -207 | Runtime validation |
| -208 | Missing generated profile header |

For -207, the bounded on-screen trace distinguishes `rt spans`, `rt package`,
`rt digest`, and `rt compat`. Failure checks remain enabled; rejected assets are
not accepted through a fallback.

## Acceptance still required

Use the candidate through OPL on the same APA HDD. Repeat the reported
play/leave/play/leave/Blood Gulch sequence, then repeat additional map switches.
Confirm sound remains correct after each switch. A successful cold launch alone
does not establish that repeated launch is fixed.

## Candidate packaging

The initial R4 package was rejected by an isolated BIOS ISO boot: the working
menu reader expected HMR2 meshes while the frozen assets contain HMR1. That
package is not suitable for installation. R4A builds the menu reader from the
recorded HEAD snapshot, paired with the frozen HMR1 assets. This leaves pending
menu work in the working tree intact. Snapshot identity and the build override
are recorded under `build/opl-qualification/relaunch-fix/snapshot/`.

## Reproduced return failure (emulator)

R4A boots the menu and loads Blood Gulch through the packaged disc with host
filesystem access disabled. On Leave Game, the log reports `WARNING:DMA 3ch
has been continued until shutdown`; the ROM loader subsequently reports
`open fail name HPS2_000.01;1` and falls back to `rom0:OSDSYS`. The isolated
window capture confirms the BIOS browser. The successful menu-to-game reset
has no corresponding DMA warning. This reproduces a transition defect, not
the reported physical stage-8 failure, so their relationship remains unproven.
Evidence is retained in `build/opl-qualification/relaunch-fix/emulator-r4a/`.

The next probe adds `hcu_file_bridge_close_all` before reset on both transitions.
Each owned descriptor is closed through `file_reader_close`, which settles the
global asynchronous FileXio read before releasing the descriptor. The handoff
watchdog is enabled before teardown. Tests cover all-slot cleanup, repeated
cleanup, reopening after cleanup, and teardown before reset/RPC rebind.
R4B rebuilds only Blood Gulch and the menu for this probe; the other map ELFs
must be rebuilt with the same fix before distributing a full candidate.

## Controlled results and full candidate

Using identical long pause-menu input, R4A again issued Leave Game but logged
active CDVD DMA, failed to open the menu ELF, and returned to the BIOS browser.
R4B completed three Blood Gulch matches and two returns to Halo's menu without
the DMA warning or loader failure. The two ISO input sets differed only in the
menu and Blood Gulch ELFs. Evidence and runner scripts are retained under
`relaunch-fix/hcu-r4a-control/` and `relaunch-fix/hcu-r4b-retry/` in the build tree.

R5 rebuilds all 13 gameplay ELFs and the menu with the fixes. Its menu and Blood
Gulch binaries match the successful three-launch probe exactly. All 14 ELFs
contain the teardown routine and pass placement checks; the smallest reserve
headroom is 7,370 bytes. Six focused host tests pass. Packaging verifies every
replacement hash and preserves the frozen ISO extents.

The physical PS2 stage-8 failure is still awaiting a hardware retry. These
emulator results establish a return-path defect and its correction, but do not
prove that it caused the original console failure. R5 is a diagnostic candidate.

## R5 cold non-Blood-Gulch startup: OPL directory-buffer violation

The user reported first-match stage 8/-203 failures for Chiron and Sidewinder
on R5. The exact R5 Chiron guest reaches gameplay in PCSX2 BIOS ISO boot.
All pinned inputs exist and their recorded sizes match. OPL b6717a's
`modules/iopcore/cdvdman/searchfile.c` declares `char cdvdman_curdir[15]` and
copies every scanned directory identifier with an unchecked `filename_len`,
then writes a terminator. Thus the limit includes the ISO `;1` suffix.

R5 root directory records put BGMAP.MAP/BGMP.HCP at offsets 202/246, before
PACKAGESLOAD.RGB;1 (18 bytes), PACKAGESMENU_AUDIO.HSB;1 (24 bytes), and
PACKAGESMENU_TEXTURES.BIN;1 (27 bytes), at offsets 1038/1090/1148. PPPKG.HCP
and SWPKG.HCP follow those unsafe entries at offsets 1208 and 1524. Searching
those files overruns OPL's stack buffer. Long names also existed in E/ and
PACKAGES/, so fixing just the two reported maps is insufficient.

R7 uses short ELF and bank names derived from the shared map table, and short
root menu/loader assets MTEX.BIN, MAUDIO.HSB and LOAD.RGB. Runtime aliases are
updated with those names. The ISO builder now checks every directory record,
including `;1`, against OPL's 15-byte buffer before accepting an image. Tests
reject an image containing the old long menu name and check all runtime bank
and menu aliases. Source-map integrity checks remain enabled. The all-map
hardware retry is still required; untested non-Blood-Gulch maps are treated as
affected until that retry.
