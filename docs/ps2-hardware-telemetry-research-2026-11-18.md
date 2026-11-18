# PS2 hardware telemetry: transport research (2026-11-18)

Scope: how to get runtime diagnostics out of the Halo PS2 guest running as an
ISO under Open PS2 Loader (OPL) on a real console. Read-only research. No code,
OPL, ISO or console was touched. Nothing below was measured on hardware.

Label legend. [verified in source] = I read the cited code. [from docs] = an
official or secondary document says so. [inferred] = my reasoning from the
cited code; not run. Anything about real hardware that is not in the repo's
own hardware logs is **unverified**.

Pins read: OPL `b3a21997` plus 9 uncommitted modifications (`git -C
submodules/opl diff`), ps2sdk fork `4960c2e2` (`submodules/ps2sdk`, origin is
the local fork `.local/forks/ps2sdk.git`; upstream is github.com/ps2dev/ps2sdk,
paths below are from the local checkout), ps2link `0c6138c`, ps2client
`4af9c6a`. Paths are relative to the repo root unless noted.

## 0. Findings at a glance

1. **The in-tree OPL fork very probably cannot emit UDP at all** (section 1.1).
   `make ingame_debug` now builds the small in-game TCP/IP stack
   (`INGAME_DRIVER=1`), and that stack compiles lwIP UDP out
   (`LWIP_UDP 0`). `udptty` still creates a UDP socket, but `sendto` then
   waits forever for an acknowledgement that no code path posts. This is new:
   neither the repo docs nor the fork's own comments mention it. Verified by
   reading source and by inspecting the built objects; **not** observed on a
   console.
2. A broadcast sender with the RX MAC off does not need ARP, so "RX off" is
   not itself a failure mode for broadcast. It does make unicast impossible.
3. Every `printf` on the game thread is a blocking SIF RPC that waits for the
   IOP to finish an Ethernet transmit. That is the cost, not the formatting.
4. The guest ships its own SDK network stack (DEV9, netman, SMAP, EE-side
   lwIP). It does not reuse OPL's `smap_driver` (name mismatch) and both
   drivers use the same DEV9 DMA callback slot. Coexistence is a real risk.
5. Recommended primary design: **a guest-owned binary UDP channel over the
   guest's own stack, fed by a lossless-with-drop-counter EE ring**, with
   OPL's udptty demoted to a text breadcrumb channel. It needs no OPL change,
   and it is the same stack the online feature already depends on.

## 1. Why the current path can fail

Current path, end to end. [verified in source]

```
guest printf (newlib) -> libcglue _write -> fioWrite (SIF RPC, blocking)
  -> IOP ROM FILEIO -> ioman -> tty0: (OPL udptty tty_write)
  -> lwip_sendto -> tcpip thread -> smap-ingame SMAPSendPacket -> wire
```

- Emitter: `src/stream/hcu_opl_diag_telemetry.c:10-23` (ready line, then one
  `printf` per second). Callers: `src/stream/hcu_main.c:1399` (inside the SPU
  feed path), `src/stream/hcu_main.c:5052-5054` (init), `src/stream/hcu_main_menu.c:2519-2521`.
- Stdout is `tty0:` through libcglue: `submodules/ps2sdk/ee/libcglue/src/ps2sdkapi.c:349-368`
  (`__libcglue_init_stdio`), `.../glue.c:259-274` (`_write`), `.../ps2sdkapi.c:223-237`
  (`__fioWriteHelper` calls `fioWrite`). The repo's own review reaches the same
  conclusion: `docs/hcu-ps2-libc-stdout-review.md` lines 6-12.

### 1.1 UDP is compiled out of the stack the fork now builds (new, high impact)

- The fork's Makefile sets `SMSTCPIP_INGAME_CFLAGS = INGAME_DRIVER=1 BARE_TX=1`
  for the telemetry build (`submodules/opl/Makefile:225`, uncommitted; the
  original `ingame_debug` left it empty, so the full stack was built).
  [verified in source]
- `modules/network/SMSTCPIP/include/lwipopts.h:220-224`: under `INGAME_DRIVER`,
  `#define LWIP_UDP 0`. This line is in the pinned upstream commit too
  (`git show HEAD:...lwipopts.h`, and the master file fetched from
  raw.githubusercontent.com/ps2homebrew/Open-PS2-Loader/master/modules/network/SMSTCPIP/include/lwipopts.h
  says the same). [verified in source]
- Built objects in the working tree agree: `nm obj/udp.o` prints nothing, and
  `obj/api_msg.o` has no `udp_new`/`udp_send` references (only `tcp_*`). Built
  at Nov 11 20:48, same minute as `OPNPS2LD.ELF`. I assume, but cannot prove,
  that this is the OPL on the console. [verified in object files]
- `udptty._start` calls `lwip_socket(AF_INET, SOCK_DGRAM, ...)`
  (`submodules/opl/modules/debug/udptty-ingame/udptty.c:192`). With UDP off,
  `netconn_new_with_proto_and_callback` still returns a connection
  (`SMSTCPIP/api_lib.c:133-170`; `do_newconn` has no UDP case,
  `api_msg.c:296-330` is inside `#if LWIP_UDP`), so the module loads. [verified in source]
- `udp_send` (`udptty.c:225-236`) calls `lwip_sendto`, which first calls
  `netconn_connect` (`sockets.c:553`). `do_connect` (`api_msg.c:484-562`)
  has no non-UDP-guarded branch for `NETCONN_UDP`, falls to `default: break`,
  and never calls `TCPIP_APIMSG_ACK`. `tcpip_apimsg` then blocks in
  `sys_mbox_fetch(conn->mbox, NULL)` (`tcpip.c:137-156`), implemented with
  timeout 0, i.e. forever (`ps2ip.c:410-454`; `sys.h:88`). [verified in source]
- Predicted effect, [inferred]: the first `tty_write` blocks forever while
  holding `tty_sema` (`udptty.c:259-268`). If the IOP `printf("UDPTTY loaded!")`
  at `udptty.c:206` routes through the new tty (IOP stdio source is not in any
  tree I have), module load itself never returns and `SifExecModuleBuffer`
  hangs the EE (section 1.5). Otherwise the first guest `printf` hangs the EE
  in `fioWrite`. Either looks like a black screen or a freeze.
- Caveat. The fork's comments describe later symptoms (memory-card read never
  returns after MagicGate). That suggests the author got further than my
  analysis predicts, or that the symptoms came from an earlier build. No hardware log of
  these runs exists in the repo (`grep` for udptty/18194 in `docs`, `plans`,
  `tests` finds only the sources listed under the evidence table). I cannot
  reconcile this, so this finding is **a static-analysis prediction, unverified
  on hardware**. Experiment E1/E2 decides it.
- The fork's own comment (`Makefile:195-198`) says the full stack "deadlocks
  with smap-ingame". That is also an unreproduced claim in a comment, and
  nothing in the repo records why.

### 1.2 TX-wait / memory-card-thread deadlock: real mechanism, now bounded

- Original `SMAPSendPacket` spun unbounded on `TxMODE0 & TX_GNP_0`; the fork
  bounds it to 1,000,000 iterations then returns -1 (`smap-ingame/xfer.c:194-206`
  in the working tree; diff shown by `git -C submodules/opl diff`). [verified in source]
- The spin runs in the lwIP thread: `SMapLowLevelOutput` is "invoked in the
  context of the tcpip-thread" (`smap-ingame/main.c:28-30`). Its priority is
  `iPrio + SYS_THREAD_PRIO_BASE` = 2 x `TCPIP_THREAD_PRIO` (`ps2ip.c:39,319-336`
  with `tcpip.c:169`), so default 2 gives 4, a very high priority on the
  IOP. A spinning priority-4 thread starves lower threads, including a
  memory-card service. With `BARE_TX` it is 40 giving 80
  (`lwipopts.h:157-163`). The comment that 0x42 gave 132 and `CreateThread`
  failed is consistent with that formula; the "below the memory-card
  service" claim is only a code comment (I did not find the ROM
  mcserv priority in any source). [verified in source for the formula, from code comments for the rest]
- The bounded spin still stalls the IOP thread for 1,000,000 polls of an
  uncached MMIO register per packet when the transmitter never clears (cable
  unplugged, no link). My rough estimate is on the order of 0.1 to 1 s per
  packet, [inferred, unmeasured]. During that time the EE caller of
  `fioWrite` is blocked in the RPC. So an unplugged cable would turn each
  telemetry line into a stall. **Unverified.**
- No flow control on transmit: `SMAPSendPacket` writes into `tx_bd[]` and the TX
  FIFO without checking that the BD slot or FIFO space is free, and the fork
  removed the TXEND/RXEND handlers
  (`smap.c:441-460,660-665` under `BARE_TX`). A burst can overrun the ring.
  So any sender must rate-limit on its own. [inferred from xfer.c:182-260]

### 1.3 Broadcast with RX MAC off, ARP, link state, wrong IP

- `udp_send` sends to `255.255.255.255:18194` and ignores `lwip_sendto`'s
  return value (`udptty.c:225-236`; confirmed on master via WebFetch of
  raw.githubusercontent.com/ps2homebrew/Open-PS2-Loader/master/modules/debug/udptty-ingame/udptty.c).
  Every failure is silent. [verified in source]
- For a broadcast destination, `etharp_output` uses `ethbroadcast`
  (`SMSTCPIP/etharp.c:609-613`) with no ARP exchange, so RX off does not
  block the first packet. For a unicast target it would: ARP replies
  cannot be received, and `ARP_QUEUEING 0` drops the packet that triggered the
  request (`lwipopts.h:168-176`). **A unicast fix is incompatible with the
  transmit-only driver** unless the destination MAC is hard-coded. [verified in source]
- The fork's BARE_TX sets only `TXMAC_ENABLE` (`smap.c:441-446`), skips
  `SpdIntrEnable`, the RXEND/EMAC3 handlers and the 5 s link timer
  (`smap.c:434-436,452-458,660-665`). Link loss is therefore never noticed.
  [verified in source]
- The in-game IP comes from OPL's front end: `set_ipconfig` copies
  `config->g_ps2_ip` etc. into `g_ipconfig` (`ee_core/src/util.c:289-322`),
  filled from `ethGetNetConfig` (`src/system.c:813,915-917`), which reads the
  live config only `ethModulesLoaded` (`src/ethsupport.c:832-838`) and
  otherwise returns the cached `lastIP/lastNM/lastGW` (zero if never set).
  The OPL wiki says to set a static IP and start the ETH device before
  launching ([from docs], github.com/ps2homebrew/Open-PS2-Loader/wiki/PS2Link-Debugging,
  fetched 2026-11-18). Launching an HDD game without ever starting the ETH
  device probably yields 0.0.0.0, in which case `smap-ingame` starts with
  `0.0.0.0` args (`smap-ingame/main.c:177-190`). Datagrams may still go out
  (`ip_route` falls back to `netif_default`, `ip.c:123-138`) but with an
  all-zero source. [inferred, unverified]
- Host-side reachability: the PC had `192.168.1.2/32` plus a host route to
  `192.168.1.10` on `enp4s0` (`docs/reports/opl-apa-qualification-2026-11-07.md`,
  "Physical PS2Link probe results"). Link-layer broadcast only reaches hosts on
  the same segment; routers do not forward `255.255.255.255`. [inferred]

### 1.4 Synchronous printf on the game thread

- `fioWrite` takes two semaphores, flushes the D-cache, and calls
  `sceSifCallRpc` in `_fio_block_mode` which `fioInit` sets to `FIO_WAIT`
  (`ps2sdk/ee/kernel/src/fileio.c:55-98,280-320`). The EE thread sleeps until
  the IOP answers. [verified in source]
- On the IOP, the FILEIO service, ioman and `tty_write` run first, then
  `WaitSema(tty_sema)` and `lwip_sendto` (blocks on the tcpip thread
  round trip) (`udptty.c:259-268`). The ROM FILEIO module is not in
  ps2sdk or OPL source, so its internal cost is unknown. [verified for the
  parts in source, ROM part not found]
- So the EE caller waits for the whole chain. The repo's own comment says
  "serial printf output stalls the guest and materially distorts frame time"
  (`src/stream/hcu_main.c:84-86`). That is an authors' statement; the repo has
  no table of the cost. **Unmeasured.**
- The 1 Hz tick sits in the SPU feed path right after its timing wrapper
  (`hcu_main.c:1385-1399`), so any stall also stalls audio feeding. [inferred]
- Whether newlib line-buffers `tty0:`: `ps2sdkapi.c:429-433` reports
  `S_IFCHR` from the path-stat helper; I did not find an `isatty`
  implementation to confirm line buffering. Existing code calls `fflush(stdout)`
  at some sites (`hcu_c5_boot.c:128`, `hcu_link.c:438`), so a sender should
  flush explicitly. [inferred]
- Format cost: one owner report is 283 + 16 x 188 about 3.3 KB of text across
  17 `printf` calls (format strings at `hcu_main.c:661-686`; line lengths
  computed with representative values). Each call is a separate RPC and, on
  udptty, a separate datagram. [inferred]

### 1.5 Two competing IOP network stacks

- Guest: loads `dev9`, `Network_Manager`, `SMAP_driver` from embedded SDK IRX
  images (`src/stream/hcu_link_net.c:101-107,261-272`, `tools/ee-world.mk:305-318`),
  then runs lwIP on the **EE** through `NetManInit` and `ps2ipInit`
  (`hcu_link_net.c:123-145`). It is called unconditionally at boot
  (`hcu_main.c:5048`), just before the telemetry init.
- OPL in-game: `ResetIopSpecial` loads `SMSTCPIP` (IOP-side lwIP), `smap`
  (smap-ingame) and `udptty` after every IOP reset when built with
  `__LOAD_DEBUG_MODULES` (`ee_core/src/iopmgr.c:100-104,108`). The guest never
  resets the IOP (no `SifIopReset` in `src/stream`), so these stay resident.
- Names do not match: OPL's smap-ingame is `IRX_ID("smap_driver", 2, 1)`
  (`smap-ingame/main.c:19`), the SDK's is `IRX_ID("SMAP_driver", 0x2, 0x1A)`
  (`ps2sdk/iop/network/smap/src/main.c:31`). `smod_get_mod_by_name` is a
  case-sensitive prefix `memcmp` (`ps2sdk/ee/sbv/src/smod.c:54-70`), so
  `resident("SMAP_driver")` (`hcu_link_net.c:73-88,261-272`) will not find OPL's
  driver and will load a second SMAP driver for the same hardware.
  [verified in source]
- Both drivers write the single-slot DMA callback table:
  `dev9RegisterPreDmaCb(1, ...)` in OPL (`smap-ingame/smap.c:666-667`) and in
  the SDK (`ps2sdk/iop/network/smap/src/smap.c:1638-1639`) into
  `dev9_predma_cbs[ctrl]` (`ps2sdk/iop/dev9/dev9/src/ps2dev9.c:281-290`).
  Last registrant wins. The SDK driver also registers DEV9 interrupt slots in a
  loop (`smap.c:1636`). [verified in source] Resulting behaviour (transmit
  stops, link reset, SMAP init hang) is unobserved.
- Who supplies DEV9 in-game is unclear. The OPL front end loads `ps2dev9`
  (`src/system.c:152-163`), but `ResetIopSpecial` loads no DEV9 module
  (`iopmgr.c:100-142`) and `smap-ingame` imports the dev9 library
  (`smap-ingame/imports.lst`). The guest's `resident("dev9")` rejects a module
  whose version major is not 2 (`hcu_link_net.c:73-88`). Source of the in-game
  DEV9 is a gap. [not found]
- lwIP thread priorities on the EE side: tcpip 0x58 (`ps2sdk/ee/network/tcpip/src/include/lwipopts.h:22,36`),
  netman Tx 0x56 (`ee/network/netman/src/rpc_client.c:85`), RPC server 0x57
  (`rpc_server.c:230`), Rx 0x59 (`rpc_server.c:114`). The guest main thread
  priority was not found in the sources I read. [verified for numbers; main
  thread priority not found]
- PCSX2 cannot show this conflict because there is no OPL there. The repo's only
  hardware network evidence is PS2Link (SDK stack, pings 0.3-0.6 ms), not
  `hcu_link_net`.

### 1.6 IRX loads that never return

- `SifExecModuleBuffer` does `sceSifCallRpc(..., mode 0, ...)` and waits
  (`ps2sdk/ee/kernel/src/loadfile.c:309-336,352-384`). If an IRX `_start`
  never returns, the EE never returns. [verified in source]
- Hardware precedent in this repo: `STAGE 8 ERROR -100 TIMEOUT 10 seconds in:
  sdrdrv` (`src/stream/hcu_boot_diag.c:147-223` implements the watchdog and
  screen). `hcu_link_net.c` itself warns that a late load "has been leaving
  SMAP inside its link setup and the screen stops redrawing"
  (comment in `hcu_link_net_prepare`, `hcu_link_net.c:263-266`).
- Applies to udptty too: a hang in `tty_write` during `_start` (section 1.1)
  is an instance. [inferred]

### 1.7 Other claims in the uncommitted OPL diff

`ioptrap` removal, `-DKPRTTY` drop, and the debug `cdvdman` flags removal are
justified only by code comments about memory-card behaviour. I found no source
or log that lets me confirm or refute them. [from code comments]
Also: the fork is uncommitted while `docs/hcu-opl-reference.md:3` still says
"unmodified". Any hardware result from this OPL is not reproducible from a
commit. [verified]

## 2. Candidate transports

Throughput numbers are theoretical from the cited constants; none were measured
on this console.

| # | Transport | Needs | Cost on game thread | Capacity | Key risks | OPL ISO compatible? |
|---|-----------|-------|--------------------|----------|-----------|--------------------|
| a | OPL udptty (current) | Diagnostic OPL build, static IP in OPL | Blocking RPC per `printf` (1.4) | Line text, <=1 datagram per call | 1.1, 1.2, 1.3, 1.5; no seq, no unicast | Yes by design, but see 1.1 |
| b | Guest binary UDP over its own SDK stack | Guest IRX (already shipped) | `sendto` MSG_DONTWAIT on EE lwIP; no RPC per record | 100 Mbit link; tens of KB/s is trivial | 1.5 coexistence if OPL also has SMAP; DHCP time | Yes: same stack as the online link |
| c | EE SIO UART (`sio_putc`) | Soldered tap and serial adapter | Busy-wait per byte | 115200 baud about 11.5 KB/s | Hardware mod; blocks when FIFO full | Yes (no OS involvement) |
| d | EE ring + egress | Ring in BSS; egress is one of a/b/c/e | Memory copy only | RAM bound | Needs an egress; IOP drain needs a custom IRX | Yes |
| e | Post-mortem to memory card / HDD / USB | Storage the game can still reach | Latency of a write; do at loading screens | Card: tens of KB per write | OPL mounts differ per mode (2e) | Memory card yes |
| f | PS2Link, ps2client, DECI2 | Launch by PS2Link, or devkit | n/a | n/a | Conflicts with OPL launching an ISO (2f) | No |
| g | On-screen text / border colour | Already in repo | GS ownership clash with renderer | Few bytes/s | Needs a person or capture card | Yes |

### 2a. OPL udptty (current)

See section 1 for failure modes. Reliability fixes and their limits:
- Unicast target: impossible with the RX-off driver (1.3) unless the MAC is
  hard-coded; broadcast is the only target that works without ARP.
- Sequence numbers and rate limits can be added on the guest side (prefix each
  line with `seq=`) but they cannot detect loss inside lwIP or the driver,
  because `udp_send` swallows errors (`udptty.c:225-236`).
- Anything beyond a heartbeat requires fixing 1.1 in the OPL build.

### 2b. Guest-owned UDP/TCP over the SDK stack

- Infrastructure exists: `hcu_link_net.c` already loads dev9/netman/smap
  (`:101-107,261-272`), initialises EE lwIP and DHCP (`:123-145`), uses non-blocking
  sockets with `MSG_DONTWAIT` (`:161-190`), and pumps from the main loop
  (`hcu_link_net_pump`, `:333-390`). Today it speaks only TCP to the directory
  host.
- A second socket `lwip_socket(AF_INET, SOCK_DGRAM, 0)` plus `lwip_sendto(...,
  MSG_DONTWAIT)` to a unicast host is the minimal change. The SDK EE lwIP's
  `lwipopts.h` has no `LWIP_UDP` override (only `MEMP_NUM_UDP_PCB` at :103), so
  UDP is the lwIP default (on); I did not build it. [inferred]
- Because RX works here, ARP and unicast work, so the host can be a single
  known IP, and the sender can skip sending until DHCP is bound
  (`ps2ip_getconfig("sm0")`, `dhcp_status == DHCP_STATE_BOUND`, used at
  `hcu_link_net.c:294,372`).
- Release builds already contain `hcu_link_net.o` (`tools/ee-world.mk:128-129`),
  so this transport needs no OPL diagnostic build. Telemetry code stays gated
  (section 5).
- Costs per datagram: EE lwIP memcpy, netman Tx thread (prio 0x56) push over SIF
  DMA to the IOP, SMAP transmit. Latency and CPU are **unmeasured**;
  mitigation is to batch (1 to 2 datagrams per second) and to cap bytes per frame.
- Wire time of a full frame at 100 Mbit/s: 1514 bytes x 8 / 100e6 about 121 us.
  [computed]
- Risks: the second smap driver (1.5) when OPL's debug modules are also
  present; DHCP can take seconds (guest uses `s_wait` counters,
  `hcu_link_net.c:249,368,379`); static-IP fallback does not exist.

### 2c. EE SIO, `sio_printf`, IOP serial

- `ps2sdk/ee/kernel/src/sio.c`: `sio_putc` busy-waits while the TX FIFO is
  full (`:72-76`), baud divisor `CPUCLK / (baud*256)` (`:52`, `CPUCLK
  294912000`, `:30`). At 115200 baud, 10 bits per byte takes about 87 us per
  byte [computed], so one 3.3 KB owner report would hold the EE for about 28 ms
  once the FIFO is full. That is nearly a whole frame. [inferred]
- OPL supports it only in its own UI build (`Makefile:188-190`, `EESIO_DEBUG`,
  `-lsiocookie`), not in the in-game path.
- `iop/debug/sior` is the opposite direction: IOP code calls the EE's
  `sio_*` over SIF RPC (`iop/debug/sior/src/sior.c:30-70`).
- Physical access on a retail console: no ps2sdk or OPL source describes a
  retail connector. A secondary search hit (Make magazine, "How to make a PS2
  serial cable") describes soldering 5 wires and a level converter to the EE;
  I could not open it to confirm. **Unverified, secondary.**
- IOP-side UART/PPC tty: OPL has `TTY_APPROACH=PPC_UART` for a Chinese-sold PPC
  adapter module (`Makefile:50-51,172-175`, `ppctty` under
  `ps2sdk/iop/debug/ppctty`). I did not evaluate it.

### 2d. EE ring buffer plus a drain

- Ring in BSS is the recommended front end for every transport: producer is
  the game thread; consumer is a low-priority EE thread or the main loop
  pump. The repo already has a pattern: `hcu_boot_diag.c` keeps its trace in
  fixed BSS ("No allocations or filesystem/network operations", `:6-8`) and uses
  a priority-0 watchdog thread (`:186`).
- IOP-side drain would need a custom IRX loaded with `SifExecModuleBuffer`
  (as `hcu_spu_hw_ps2.c:146` does for SPU) that DMA-reads the ring through
  `sifman`; that still needs an egress, so it only helps if the egress is an
  IOP-owned stack (OPL's smap-ingame). Not recommended: it adds a module that
  can hang `SifExecModuleBuffer` (1.6).
- EE-to-IOP DMA primitive: `sceSifSetDma` (`ps2sdk/ee/kernel/include/sifdma.h:65`).

### 2e. Post-mortem to memory card, HDD, USB

- What OPL leaves for the game depends on game mode: `ResetIopSpecial` loads
  USB drivers only for `BDM_USB_MODE`, iLink/MX4SIO for their modes, SMB
  modules for `ETH_MODE`, and **nothing** for `HDD_MODE`
  (`ee_core/src/iopmgr.c:119-141`). An APA-installed game therefore sees no
  `mass:`, no `hdd0:` and no `pfs0:` unless the guest loads those drivers
  itself. `docs/hcu-opl-reference.md` says the same about asset profiles
  (profile table, "opl-usb ... not an OPL game ISO"). [verified in source]
- Memory card: the guest already loads `rom0:XMCMAN/XMCSERV` and calls
  `mcInit` (`src/stream/hcu_main_menu.c:1193-1195`) for session data, so
  `mc0:` writes are an existing, already-used path. OPL's MCEMU/VMC may
  redirect `mc0:` when enabled; I did not check which modules are active for
  this ISO. The fork's comments say a debug path hung the card read
  (1.7), so card use at the same time as a network stack is a risk.
- Use it as post-mortem only: dump the ring at map boundaries or when
  `hcu_boot_diag` reports a fault. Do not write from the exception path:
  `hcu_boot_diag_exception` deliberately avoids stdout, FileXio and network
  (`hcu_boot_diag.c:150-153`).
- Write latency on real cards and HDD: **unmeasured**.

### 2f. PS2Link, ps2client, DECI2

- PS2Link ports: TCP 0x4711 request, UDP 0x4712 console/command
  (`ps2link/include/hostlink.h:8-10`; `ps2client/src/ps2link.c:49,55,69`).
  0x4712 is decimal 18194, the same port udptty uses. ps2client `listen` binds
  the UDP console socket (`ps2link.c:49`). [verified in source]
- It does not coexist with an OPL-launched ISO because OPL's ee_core resets
  the IOP (`iopmgr.c:158-182`, `New_Reset_Iop`) and loads only its own
  modules. PS2Link is a program you run before the program under test; it
  holds its user thread until reset (hardware observation in
  `docs/reports/opl-apa-qualification-2026-11-07.md`, "Physical PS2Link probe
  results"). [inferred from both]
- The repo already used PS2Link successfully on this console for probes
  (same report): ELF loaded and text visible, pings 0.3-0.6 ms. That proves
  the SDK stack works under PS2Link, not under OPL.
- DECI2: OPL has `deci2_debug` (`Makefile:272-276` and the `DECI2_DEBUG`
  blocks), needing Sony host tools. I found no ps2sdk/OPL document describing
  that host side. [not found]
- The OPL wiki lists only `make debug` plus `ps2client listen` as the workflow
  ([from docs], github.com/ps2homebrew/Open-PS2-Loader/wiki/PS2Link-Debugging).
  It says nothing about the in-game udptty path.

### 2g. On-screen and border-colour channel (already hardware-proven here)

`hcu_boot_diag.c` prints stages with `scr_printf` and sets `DEBUG_BGCOLOR`
(`:194-205`), and the user read colours and text on the console
(`opl-apa-qualification-2026-11-07.md`, "Full menu hardware failure"). Useful
for boot stage liveness only. It takes over the GS, so it cannot run with the
production renderer. [verified]

## 3. What to transmit and how

### 3.1 What the current output can and cannot show

- Can show: process alive (1 Hz `ms=` line, `hcu_opl_diag_telemetry.c:22`),
  owner capacities/used/high/failures/resets at boot, map boundaries and
  shutdown (`hcu_main.c:661-686`, call at `:1477`).
- Cannot show: anything per frame, spikes shorter than 1 s, causality between
  frame time and subsystem (the 1 Hz line has no timing at all), loss, order,
  which session a line belongs to. `ps2-listen.sh` adds no timestamps.
- The opt-in C3 text counters and timing exist behind
  `HALO_PS2_C3_TELEMETRY`/`HALO_PS2_C3_TIMING` (`hcu_main.c:84-105`), and the
  phase probe publishes through PINE, which is PCSX2-only (`hcu_main.c:103`).

### 3.2 Record design (proposal; nothing here is implemented)

Use fixed-size little-endian binary records in an EE ring, not formatted text.

Datagram header, 16 bytes:
`magic u16 'TH'`, `ver u8`, `flags u8`, `session u32`, `seq u32`,
`ring_dropped u32` (cumulative records lost to overwrite).
`session` = EE Count at boot mixed with a counter, so a reboot is recognisable.

Records, each `type u8, len u8, ee_count u32, payload`:
- FRAME (per frame): frame number u32, frame cycles u32, 4 phase cycle
  counters u32, flags u32. About 30 bytes with header.
- OWNER (1 Hz or at map events): 16 owners x (used, high, failures, resets) u32
  = 256 bytes. The existing struct has 5 u32 per sample
  (`src/stream/hcu_owner_telemetry.h:54-60`; the CE-side counters add
  `submitted`, `halo_ps2_owner_counters.h:9-13`).
- EVENT (rare): map change, boot stage, fault, network state.

Sizes: per second 30 x 30 + 256 + header about 1.2 KB, against about 3.3 KB for
one text owner report plus the heartbeat. [computed]

Timestamps: EE Count at 294.912 MHz. The repo already treats 294912 cycles
as 1 ms (`hcu_main.c:1393`, `294912u * 3u` for 3 ms). A 32-bit Count wraps
every 2^32 / 294,912,000 = 14.56 s [computed], so the host must unwrap using
record order; a u32 per record is enough.

Ring policy: single-producer ring in BSS, fixed 8 to 32 KB, overwrite oldest
and increment `ring_dropped`. Never block the game thread, never allocate.
Flush at most one datagram per N frames. Drop the datagram, not the frame, if
the socket would block.

Sampling: FRAME every frame while the budget allows, but decimate to every
2nd or 4th frame when the sender reports a backlog; always send OWNER and EVENT.
Use deltas (counter minus previous) for failures/resets to keep records small,
with an absolute value once per second so loss does not accumulate error.

### 3.3 Cost budget at 30 FPS (33.3 ms per frame)

None of these costs were measured; they are targets and estimates.

| Item | Estimate | Basis |
|------|----------|-------|
| Write a 30-byte FRAME record to the ring | well under 1 us (tens of EE instructions) | [inferred] |
| Read Count (`timer_cycles`) | negligible | already used at `hcu_main.c:1380-1385` |
| One non-blocking `sendto` per N frames on EE lwIP | unknown; target <0.3 ms mean, <1 ms max | **design budget, not a measurement** |
| One `printf` today | unknown; repo says it distorts frame time | `hcu_main.c:84-86`, unmeasured |
| Wire time of 1.4 KB datagram | about 0.11 ms | [computed] |

Proposed hard cap: telemetry may use at most 1 percent of the frame (about
0.33 ms) on the game thread; the sender measures its own cost with Count and
auto-decimates above that. Whether the cap holds is experiment E5.

## 4. Host side

`ps2-listen.sh` is a 20-line Python loop that binds `0.0.0.0:<port>`, writes each
datagram to stdout verbatim and appends a newline if missing
(`ps2-listen.sh:7-20`). [verified] Limits: no timestamps, no sequence/loss
detection, no persistence, no session notion, cannot parse binary.

Proposed receiver (`tools/ps2_telemetry_rx.py`, not written):
1. Bind UDP (default 18194 for legacy text, a separate port for binary).
   Accept both: datagrams starting with magic `TH` are binary, otherwise text.
2. Track `session`. A new session id starts a new log file (reconnect or reboot);
   print the old session's summary.
3. Per session keep expected `seq`. Gap means lost datagrams: log a GAP event
   with missing count. Small reorder window (e.g. 8 datagrams); anything older is
   a late arrival and is flagged, not silently reordered.
4. Record `ring_dropped` deltas separately from network gaps.
5. Unwrap EE Count into 64-bit cycles, convert to ms (/294912), stamp with host
   receive time too.
6. Output: raw `.bin` (append, the source of truth) plus `.jsonl`, one object per
   record. Flush every record. Rotate by session.
7. Legacy text path: feed lines to the existing parsers. `tools/c2_guest_run.py`
   recognises `HALO_PS2_LOCAL owner-telemetry ` lines (`:98,112,366`) and
   `tests/test_c2_guest_parse.py:100-111` holds a sample report.

Testing against existing code, no PS2 needed:
- `tests/hcu_owner_telemetry_main.c`, `tests/render_dma_telemetry_main.c`,
  `tests/hcu_ce_owner_counters_main.c` exercise the counter structs. Add a host
  C test that fills those structs, calls the same record encoder the guest will
  use (written to compile on the host), and writes a datagram stream to a file.
- Python test replays that stream with injected loss, duplication, reordering,
  a session change and a Count wrap, and asserts the JSONL equals the input
  counters. Because the encoder is shared C, host and guest cannot drift.
- Round-trip against PCSX2: the guest sends to the PCSX2 Sockets host, which
  already answers `hcu_link_net` DHCP (`hcu_link_net.c:132-135` comment).
  That tests the guest UDP path without hardware; it does not test coexistence.

## 5. Release safety, one codebase

Current gate. [verified in source]
- Source marker in `src/stream/hcu_opl_diag_telemetry.c:13,22` and compile
  switches `WORLD_HCU_OPL_DIAG_TELEMETRY` (`tools/ee-world.mk:133-135,611-613`).
  Flags `--opl-diagnostic-telemetry` require `--boot-diagnostics` and
  `--asset-profile opl-iso` (`tools/hcu_parent_link_probe.py:318-319`).
- ISO builder: `LIVE_TELEMETRY_MARKER`, `assert_release_omits_live_telemetry`,
  `assert_diagnostic_elves_have_live_telemetry`
  (`tools/build_hcu_opl_iso.py:152-170`), tests in
  `tests/test_opl_diag_telemetry_gate.py`.
- Release builder re-checks the marker and the link-probe metadata
  (`build/release-2026-11-11-online/build_release.py:20,91-102`).

Gaps to close when binary telemetry is added:
- The gate is a byte search for one string. A binary encoder will not contain it
  unless it is put there. Keep a `const char` containing
  `HALO_PS2_OPL_DIAG_TELEMETRY` in the telemetry object, and keep that object in
  `EE_OBJS` only under the existing Makefile switch.
- Add a symbol check: `nm` the release ELF and fail if any `hcu_telemetry_*`
  symbol exists (symbols survive strip only if not stripped; the release script
  uses `--strip-debug`, which keeps them, `build_release.py:98-99`).
- Call sites: use a macro that expands to nothing without the define, like the
  existing `#if defined(HALO_PS2_OPL_DIAG_TELEMETRY) ...` blocks
  (`hcu_main.c:5052`, `hcu_main_menu.c:2519`) so game logic stays identical.
- Never gate behaviour on a runtime flag: a release ELF must not contain the
  sender at all. This also keeps UDP code out of the online build.
- The existing C3 text counters (`HALO_PS2_C3_TELEMETRY`) are not covered by
  the marker gate; they are off by default (`hcu_main.c:86-92`). Keep them off
  in release or extend the gate to their strings. [verified in source]
- Release OPL: the user's play ISO is launched by an OPL without udptty
  (`ps2-listen.sh:2-4` says so). In that case `printf` goes to the ROM tty,
  whose cost and destination I could not determine. [not found]

## 6. Recommendation and minimal experiments

### 6.1 Ranked design

1. **Binary UDP over the guest's own SDK stack, fed by an EE ring** (2b + 2d).
   Why first: no OPL modification, unicast works because RX is on, one sender
   with sequence numbers, a drop counter and a session id, cost bounded by
   construction, same stack the online feature will depend on anyway. All of its
   hardware behaviour is **unverified**.
2. **Memory-card post-mortem of the same ring**, dumped at map boundaries or on
   a fault (2e). Cheap insurance when the network is unavailable. Unverified.
3. **Keep OPL udptty only as a boot-stage breadcrumb** and only after
   experiment E1/E2 show it can send at all. Do not put per-frame data on it.
4. **EE SIO** (2c) only if hardware access is accepted; best for crashes
   before any stack is up. Unverified, secondary source only.
5. **On-screen/border colour** (2g) stays as the proven last resort.
6. PS2Link/DECI2: do not pursue for ISO telemetry.

### 6.2 Experiments (each is a real-console run; none done)

| ID | Question | Setup | Expected | Pass | Fail |
|----|----------|-------|----------|------|------|
| E0 | Is UDP really absent in the built stack? | Already done offline: `nm obj/udp.o`, `nm obj/api_msg.o`, read `do_connect` | No `udp_*` symbols | n/a | n/a (result recorded in 1.1) |
| E1 | Does current diagnostic ISO emit anything? | Current OPL ELF + diagnostic ISO; PC runs `tcpdump -ni <if> udp port 18194` and `ps2-listen.sh`; static IP set in OPL, ETH device started first | Prediction from 1.1: no datagram and a hang or black screen; the alternative is the ready line and 1/s heartbeat | At least the ready line within 60 s then 1 line per second for 5 min, game reaches menu | No datagram, or game stuck; use tcpdump to split NIC/link from app |
| E2 | Does enabling UDP fix it? | User rebuilds OPL with `LWIP_UDP 1` under `INGAME_DRIVER`, same ISO | Heartbeat appears | Same as E1 pass | Still nothing: look at link LEDs and tcpdump |
| E3 | Does guest-owned UDP work on hardware under a plain OPL (no udptty)? | Release-style OPL, guest sends 1 datagram per second with seq and session to the PC; HDD game, DHCP | Datagrams at 1 Hz, seq contiguous | 300 consecutive seq, none missing, game at normal frame rate | Missing seq, no address, or a hang at `hcu_link_net_prepare` |
| E4 | Coexistence with OPL debug modules | E3 on the diagnostic OPL (needs E2 passed) | Possible conflict from 1.5 | Both OK or a clean, documented failure | Hang; then telemetry must disable one stack |
| E5 | Real cost per call | Time `sendto`/flush with Count around the call for 10,000 frames; output p50/p99/max in a datagram | Cost within budget | p99 below 0.33 ms (1 percent of 33.3 ms) | Above: increase decimation |
| E6 | Link loss behaviour | E3 then unplug cable 10 s and replug | Frame time unchanged, `ring_dropped` rises, resume | No stall over 1 frame; session continues | Stall or crash |
| E7 | Memory card dump | Write 64 KB ring at a loading screen; read file on PC | File matches, writes finish | Completes in under 2 s (design target) and contents match | Slower, corrupt, or card hang |
| E8 | printf cost baseline | Same measurement around a single `printf` in the diagnostic build (after E2) | Baseline for the case against text | Number recorded | n/a |

Until E1 to E3 run, treat every transport as unverified on real hardware.

## Evidence table

| Claim | Source | Label |
|-------|--------|-------|
| Guest emits one `printf` per second | `src/stream/hcu_opl_diag_telemetry.c:10-23` | [verified in source] |
| Tick is in the SPU feed path | `src/stream/hcu_main.c:1385-1399` | [verified in source] |
| Owner report is 17 lines | `src/stream/hcu_main.c:661-686` | [verified in source] |
| Repo says serial printf distorts frame time | `src/stream/hcu_main.c:84-86` | [verified in source] (author claim) |
| Stdout is `tty0:` via `fioWrite` | `ps2sdk/ee/libcglue/src/ps2sdkapi.c:349-368,223-237`; `glue.c:259-274` | [verified in source] |
| `fioWrite` blocks on a SIF RPC | `ps2sdk/ee/kernel/src/fileio.c:55-98,280-320` | [verified in source] |
| udptty broadcasts to 255.255.255.255:18194, ignores errors | `submodules/opl/modules/debug/udptty-ingame/udptty.c:225-236` and upstream master | [verified in source] |
| `LWIP_UDP 0` under `INGAME_DRIVER` | `SMSTCPIP/include/lwipopts.h:220-224`; upstream master | [verified in source] |
| Fork builds INGAME_DRIVER=1 BARE_TX=1 | `submodules/opl/Makefile:225-226` (uncommitted) | [verified in source] |
| Built stack has no UDP code | `nm obj/udp.o` empty; `obj/api_msg.o` no `udp_*` | [verified in object files] |
| UDP `do_connect` never acks, `tcpip_apimsg` waits forever | `api_msg.c:484-562`; `tcpip.c:137-156`; `ps2ip.c:410-454` | [verified in source] |
| Resulting udptty hang on first write | derived from the above | [inferred], unverified on hardware |
| Broadcast needs no ARP | `SMSTCPIP/etharp.c:609-613` | [verified in source] |
| ARP queueing off | `lwipopts.h:168-176` | [verified in source] |
| BARE_TX TX-only driver | `smap-ingame/smap.c:434-458,660-665` | [verified in source] |
| Bounded TX spin | `smap-ingame/xfer.c:194-206` | [verified in source] |
| tcpip thread priority = 2 x define | `ps2ip.c:39,319-336`; `tcpip.c:169` | [verified in source] |
| Memory-card claims in the diff | comments in `git -C submodules/opl diff` | [from code comments] |
| In-game IP from OPL front-end config | `ee_core/src/util.c:289-322`; `src/system.c:813,915-917`; `src/ethsupport.c:832-838` | [verified in source] |
| Wiki: static IP and start ETH device | github.com/ps2homebrew/Open-PS2-Loader/wiki/PS2Link-Debugging | [from docs] |
| OPL loads SMSTCPIP/smap/udptty each IOP reset | `ee_core/src/iopmgr.c:100-108,158-182` | [verified in source] |
| HDD mode loads no storage drivers in-game | `ee_core/src/iopmgr.c:119-141` | [verified in source] |
| OPL smap is `smap_driver`; SDK is `SMAP_driver` | `smap-ingame/main.c:19`; `ps2sdk/iop/network/smap/src/main.c:31` | [verified in source] |
| `smod_get_mod_by_name` is case-sensitive prefix match | `ps2sdk/ee/sbv/src/smod.c:54-70` | [verified in source] |
| Both drivers use DMA callback slot 1 | `smap-ingame/smap.c:666-667`; `ps2sdk/iop/network/smap/src/smap.c:1638-1639`; `ps2dev9.c:281-290` | [verified in source] |
| Guest loads its own dev9/netman/SMAP, DHCP, TCP | `src/stream/hcu_link_net.c:73-145,261-272` | [verified in source] |
| Guest never resets the IOP | `grep SifIopReset src/stream` finds none | [verified] |
| EE lwIP thread priorities 0x56-0x59 | `ps2sdk/ee/network/tcpip/src/include/lwipopts.h:22,36`; `netman/src/rpc_client.c:85`; `rpc_server.c:114,230` | [verified in source] |
| `SifExecModuleBuffer` blocks | `ps2sdk/ee/kernel/src/loadfile.c:309-336,352-384` | [verified in source] |
| sdrdrv hang watchdog | `src/stream/hcu_boot_diag.c:150-205`; `opl-apa-qualification-2026-11-07.md` | [verified in source] / hardware report |
| EE `sio_putc` busy-waits; baud formula | `ps2sdk/ee/kernel/src/sio.c:30,52,72-76` | [verified in source] |
| About 87 us per byte at 115200 | 10 bits / 115200 | [computed] |
| `sior` is IOP-to-EE | `ps2sdk/iop/debug/sior/src/sior.c:30-70` | [verified in source] |
| PS2Link ports 0x4711/0x4712 | `ps2link/include/hostlink.h:8-10`; `ps2client/src/ps2link.c:49,55,69` | [verified in source] |
| Memory card already initialised in guest | `src/stream/hcu_main_menu.c:1193-1195` | [verified in source] |
| Release marker gate | `tools/build_hcu_opl_iso.py:152-170`; `tests/test_opl_diag_telemetry_gate.py`; `build/release-2026-11-11-online/build_release.py:20,91-102`; `tools/ee-world.mk:133-135,611-613` | [verified in source] |
| Count 294.912 MHz, wraps 14.56 s | `hcu_main.c:1393` (`294912u * 3u`); 2^32/294912000 | [verified in source] / [computed] |
| `docs/hcu-opl-reference.md` says "unmodified" | `docs/hcu-opl-reference.md:3` | [verified]; contradicts the uncommitted fork |
| PS2Link ran on the console; pings 0.3-0.6 ms | `docs/reports/opl-apa-qualification-2026-11-07.md`, "Physical PS2Link probe results" | hardware report in repo |
| Retail EE serial needs soldering | search snippet, Make magazine | secondary, unverified |
| Text cost about 3.3 KB per owner report | format strings at `hcu_main.c:661-686`, representative values | [computed] |

## Open questions

1. Does the OPL ELF currently on the console contain the UDP-less stack built
   Nov 11 20:48? Which build has the user actually run, and what did it print?
2. Why did the author conclude the full stack "deadlocks with smap-ingame"? No log is kept.
3. Does IOP `printf("UDPTTY loaded!")` route through the tty device at module
   start (decides whether the hang is at module load or at the first game printf)?
4. Which module provides DEV9 in-game for an HDD-launched game, and what version?
5. What happens when SDK `SMAP_driver` loads while OPL's `smap_driver` is
   resident (transmit stops, link reset, hang)?
6. What is the guest main thread's EE priority relative to the lwIP threads
   (0x56-0x59)? Does the guest's pump get starved?
7. What does the retail ROM `tty` device do with `printf` when no udptty is loaded (release OPL)?
8. Real per-call cost of `fioWrite` on this chain, and of `sendto` through netman.
9. Does newlib flush `tty0:` per line?
10. Is the physical memory card access safe while a network stack is up (the
    fork's comments say not with debug modules)?

## What I could not find

- Source for the ROM FILEIO module or the ROM `tty` device (closed IOP ROM).
- Source or log proving the memory-card, ioptrap and Kprintf claims in the
  OPL diff; only code comments exist.
- Any hardware log of the udptty path in this repo.
- A primary document for the retail PS2 EE SIO pinout or IOP UART access.
- Documentation of DECI2/DTL-T10000 host tooling.
- The ps2sdk/OPL source that loads DEV9 for the in-game IOP.
- Throughput or latency measurements for netman/SMAP on real hardware.
- Guest main-thread priority.
- Any OPL issue-tracker report about `ingame_debug` UDP (I read the wiki page
  and fetched upstream files but did not search the issue tracker in depth).

## Implemented design (2026-11-18)

The section 6.1 recommendation is built. Hardware behaviour is still unverified until E3 to E7 run.

- **Wire format and ring:** `src/stream/hcu_telemetry_wire.{c,h}`, plain C11 shared by the guest and the host
  tests. Datagram header `'TH'`, version, flags, session, seq, ring_dropped; records are FRAME (period, work
  before present, present sleep, sound feed time and maximum, sender cost, flags), OWNER (16 owners x used,
  high, failures, resets) and EVENT (boot, map phase as an FNV-1a hash, network, fault, shutdown, cost).
- **Sender:** `src/stream/hcu_telemetry.{c,h}`, compiled only with `HALO_PS2_TELEMETRY`. One call per
  gameplay and menu frame brings the guest's network up without the online directory
  (`hcu_link_net_pump_until_address`) and sends at most two datagrams every 15 frames with `MSG_DONTWAIT`.
  It times itself and halves the FRAME rate above 1 percent of a frame.
- **Static address:** a PS2 on a direct cable has no DHCP server, so telemetry builds set
  `HCU_NET_STATIC_IP` (default 192.168.1.10, receiver 192.168.1.2, UDP 18195). The address is applied with
  `ps2ip_setconfig` after `ps2ipInit`: `libcglue_inet_addr` returns 0 until `ps2ipInit` installs lwIP into
  libcglue (`submodules/ps2sdk/ee/libcglue/src/socket.c:377-386`), which is why the first build never got an
  address.
- **Memory-card fallback:** when the network has no address, the ring is drained to `mc0:/HALOPS2/TELEM.BIN`
  at map boundaries and at the hand-off, in the receiver's `--file` framing (u16 length, datagram), capped at
  256 KiB.
- **Build and gates:** `tools/hcu_parent_link_probe.py --telemetry [--telemetry-ps2-ip IP|""]
  [--telemetry-host IP] [--telemetry-port N]` (`WORLD_HCU_TELEMETRY` in `tools/ee-world.mk`). The ISO gate
  (`tools/build_hcu_opl_iso.py`) refuses the marker `HALO_PS2_TELEMETRY_V1` and the symbol
  `hcu_telemetry_service` without `--allow-live-telemetry`.
- **Receiver:** `python3 tools/ps2_telemetry_rx.py [--port 18195] [--out build/telemetry]`, or `--file` for a
  saved stream or card dump.

**PCSX2 result (2026-11-18, static-address build, DEV9 Sockets):** the menu ELF and the Blood Gulch ELF each
opened a session. The gameplay session delivered 5,129 consecutive FRAME records with no sequence gaps and
no ring drops. Median frame period was 33.37 ms (p99 44.2 ms). Sender cost was p99 0.058 ms and maximum
0.089 ms, against the 0.33 ms budget, so no decimation. This proves the code path in the emulator. It
does not prove that the guest's stack and OPL's in-game modules coexist on hardware (E4), and it does not
measure real-console cost (E5).

### Wire version 2: per-phase, counters, context, spikes

Version 1 could say whether a frame was slow in the render work, the vsync wait or between render ticks, but
not which subsystem was responsible. Version 2 adds three per-frame records and one event. The receiver
still reads version 1.

- **PROBE (type 4):** the frame's `hcu_c3_frame_probe` (`src/stream/hcu_c3_phase_probe.h`, 69 words):
  views build, GS wait, video wait, submit, publication, and inside the views visibility, clip, sort, world,
  objects, HUD, overlay and other, plus texture-cache loads, evictions and refusals. Telemetry builds turn on
  `HALO_PS2_C3_PHASE_PROBE` (`tools/ee-world.mk`), which prints nothing.
- **COUNTERS (type 5):** objects drawn, triangles, FX drawn, effects selected, model and texture misses,
  active and refused sound voices, disc bytes and time (every `hcu_c2_read_at`), and the snapshot's object,
  effect, decal, FX-request, particle-root and FX-dropped counts.
- **CONTEXT (type 6):** firing, zoom level, in a vehicle, alive, view count, players in the game, local
  players (read from CE in `src/stream/hcu_telemetry_ce.c`); body, shield and the held weapon's rounds from the
  snapshot's HUD values; and an FNV-1a hash of the map partition name.
- **SPIKE event (code 7):** sent for every frame over 36 ms, never decimated. It names which coarse phase
  (work, present, outside) grew most over its running average and by how many milliseconds.

A frame's records are now sent when the next frame starts, so FRAME's period is the frame's own duration
rather than the gap since the previous one. The sender sends up to 4 datagrams every 5 frames (about
13 KB/s at 30 FPS).
`python3 tools/ps2_telemetry_report.py SESSION.jsonl` joins the records by frame number. It prints each
phase's median, p95 and p99, and for every spike the phases that grew most against their median, what the
player was doing, and the work counts for that frame.
