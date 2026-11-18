#!/usr/bin/env python3
"""A repeatable online match for measuring the console's link (plan: online responsiveness, step 0d).

Starts, all on this PC:
  - an OpenCE host (scripted, Blood Gulch slayer, no forced deaths),
  - a second OpenCE client playing the engine's scripted "bot" input (walks and strafes in circles, turns, jumps,
    fires, throws grenades): the remote player the console sees,
  - the console's companion (tools/ps2_link_bridge.py) with HALO_PS2_LINK_STATS,
  - the telemetry receiver (tools/ps2_telemetry_rx.py),
  - PCSX2 on a telemetry ISO in its own Xvfb display, with the online settings of tools/launch_pcsx2_online.sh,
then joins the match from the console menu and plays a fixed pad script: run, strafe and jump, fire.

    python3 tools/online_scenario.py --iso /tmp/HALO_PS2_telemetry_20261118.iso --name baseline \\
        [--out /home/ai/.cache/ps2-telemetry-runs] [--companion build/companion/v44/halo] [--pylib DIR]

Writes <out>/<name>/: host.log, client.log, bridge.log, companion-stats.jsonl, rx/ (telemetry), pad.jsonl (what the
pad script pressed and when), shots/ (a screenshot per phase). Report: tools/ps2_telemetry_report.py on the rx session.

Needs Xvfb, PCSX2 (PCSX2 env or ~/.local/bin/pcsx2), python-xlib (pip install python-xlib, or --pylib with a
directory that has it) and Pillow. All three OpenCE processes run the same companion binary, so they share a network
version.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DISPLAY = ":232"
LINK_PORT = 6469
# The console's menu path into the companion's direct invite (Online, the link server row, Blood Gulch, start), as the
# 2026-11-13 two-client runs used it.
MENU_KEYS = "k wait1.5 Down wait0.8 k wait1.5 k wait1.5 k wait1.2 Return wait25 k"
# PCSX2 keyboard binds (the halo-ps2-pcsx2 PCSX2.ini): W forward, A/D strafe, K (Cross) jumps, Q (L1) fires on this
# port, E (R1) throws a grenade.
PHASES = (
    ("run", ["w:4", "w:4", "w:4", "w:4", "w:4", "w:4", "w:4", "w:4", "w:4", "w:4", "w:4", "w:4", "w:4", "w:4",
             "w:4"]),
    ("strafe-jump", ["a:2", "k", "d:2", "k", "a:2", "k", "d:2", "k"] * 7),
    ("fire", ["q:1.5", "wait0.5", "w:1", "q:1.5", "wait0.5", "d:1"] * 10),
)
# --phases aim: L2 (key 1) held with fire. Telemetry builds aim the console's control at the nearest remote player where
# the console draws it (hcu_online_runtime.c), so hits measure aiming at what the screen shows.
AIM_PHASES = (
    ("aim-fire", ["1>q:1.5", "wait0.6"] * 80),
)


class Keys:
    def __init__(self, display: str, pylib: Path | None):
        if pylib:
            sys.path.insert(0, str(pylib))
        from Xlib import X, XK, display as xdisplay  # noqa: PLC0415
        from Xlib.ext import xtest  # noqa: PLC0415
        self.X, self.XK, self.xtest = X, XK, xtest
        self.d = xdisplay.Display(display)

    def press(self, token: str, log) -> None:
        hold = 0.12
        if token.startswith("wait"):
            time.sleep(float(token[4:]))
            return
        if ":" in token:
            token, h = token.split(":")
            hold = float(h)
        # "1+q" holds both keys together; "1>q" presses 1 first and q 0.3 s later (the test aim is on before the
        # trigger: a semi-automatic weapon fires its one round when the trigger goes down)
        lead = ">" in token
        codes = [self.d.keysym_to_keycode(self.XK.string_to_keysym(part if len(part) > 1 else part.lower()))
                 for part in re.split(r"[+>]", token)]
        log.write(json.dumps({"t": time.time(), "key": token, "hold": hold}) + "\n")
        for i, code in enumerate(codes):
            if lead and i:
                self.d.sync()
                time.sleep(0.3)
            self.xtest.fake_input(self.d, self.X.KeyPress, code)
        self.d.sync()
        time.sleep(hold)
        for code in reversed(codes):
            self.xtest.fake_input(self.d, self.X.KeyRelease, code)
        self.d.sync()
        time.sleep(0.15)

    def script(self, tokens: str | list[str], log, check=None) -> None:
        for token in tokens.split() if isinstance(tokens, str) else tokens:
            self.press(token, log)
            if check:
                check()


class WrongGame(RuntimeError):
    pass


def joined_check(pcsx2_log: Path):
    """Raises WrongGame as soon as the console joins anything but this run's direct game (a public server)."""
    def check() -> None:
        if not pcsx2_log.is_file():
            return
        for match in re.finditer(r"link-join id=\d+ map=(\S+)", pcsx2_log.read_text(errors="replace")):
            if match.group(1) != "bloodgulch":
                raise WrongGame(f"the console joined a game on {match.group(1)}, not the direct bloodgulch game")
        for match in re.finditer(r"link-game id=\d+ name=(.*?) map=", pcsx2_log.read_text(errors="replace")):
            if match.group(1) != "DIRECT GAME":
                raise WrongGame(f"the browser lists another game ({match.group(1)}): HALO_PS2_LINK_DIRECT_ONLY "
                                "did not take effect")
    return check


def screenshot(display: str, path: Path, pylib: Path | None) -> float:
    """Saves the screen; returns the mean brightness of the PCSX2 picture area."""
    if pylib:
        sys.path.insert(0, str(pylib))
    from PIL import Image  # noqa: PLC0415
    from Xlib import X, display as xdisplay  # noqa: PLC0415
    d = xdisplay.Display(display)
    root = d.screen().root
    g = root.get_geometry()
    raw = root.get_image(0, 0, g.width, g.height, X.ZPixmap, 0xFFFFFFFF)
    image = Image.frombytes("RGB", (g.width, g.height), raw.data, "raw", "BGRX")
    image.save(path)
    grey = image.convert("L").crop((0, 60, min(1050, g.width), min(650, g.height)))
    return sum(grey.getdata()) / max(1, grey.width * grey.height)


def kill_stale(companion: Path) -> None:
    """Earlier hosts or companions hold the link port and answer the console in place of this run's."""
    me = os.getpid()
    for line in subprocess.run(["ps", "-eo", "pid,args"], capture_output=True, text=True).stdout.splitlines()[1:]:
        pid_text, _, args = line.strip().partition(" ")
        pid = int(pid_text)
        if pid != me and (str(companion.resolve()) in args or f"Xvfb {DISPLAY}" in args or
                          "ps2_telemetry_rx.py" in args):
            try:
                os.kill(pid, signal.SIGTERM)
            except ProcessLookupError:
                pass
    time.sleep(2)


def pcsx2_ini(data: Path, template: Path) -> None:
    """A PCSX2 data directory of its own, copied from `template` (a -datapath directory: its PCSX2/inis hold the
    renderer and pad binds, its PCSX2/memcards the console's saved settings, which include the link server's address
    and port the menu dials), with the online launcher's settings forced on (HostFs, DEV9 Sockets, multitap)."""
    ini = data / "PCSX2/inis/PCSX2.ini"
    if not ini.is_file():
        source = template / "PCSX2"
        if not (source / "inis/PCSX2.ini").is_file():
            sys.exit(f"no PCSX2 settings in {source}/inis (run tools/launch_pcsx2_online.sh once, or pass "
                     "--pcsx2-template)")
        shutil.copytree(source, data / "PCSX2", ignore=shutil.ignore_patterns("sstates", "snaps", "cache", "logs"))
    text = ini.read_text()
    # The frame limiter stays on: link timing is only meaningful at the console's real pace.
    for key, value in (("HostFs", "true"), ("EthEnable", "true"), ("EthApi", "Sockets"), ("EthDevice", "Auto"),
                       ("MultitapPort1", "true"), ("FrameLimitEnable", "true")):
        text = re.sub(rf"(?m)^{key} = .*$", f"{key} = {value}", text)
    ini.write_text(text)


def wait_for(path: Path, pattern: str, seconds: float) -> str | None:
    end = time.time() + seconds
    while time.time() < end:
        if path.is_file():
            match = re.search(pattern, path.read_text(errors="replace"))
            if match:
                return match.group(0)
        time.sleep(1)
    return None


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--iso", type=Path, required=True)
    parser.add_argument("--name", required=True)
    parser.add_argument("--out", type=Path, default=Path("/home/ai/.cache/ps2-telemetry-runs"))
    parser.add_argument("--companion", type=Path, default=ROOT / "build/companion/v44/halo")
    parser.add_argument("--data-root", type=Path, default=ROOT / "data/retail")
    parser.add_argument("--pcsx2-template", type=Path, default=Path.home() / ".local/share/halo-ps2-pcsx2",
                        help="PCSX2 -datapath to copy settings and memory cards from (the card holds the console's "
                             "saved link server address; it must point at this PC's port --link-port)")
    parser.add_argument("--link-port", type=int, default=LINK_PORT)
    parser.add_argument("--phases", choices=("default", "aim"), default="default")
    parser.add_argument("--no-bot", action="store_true",
                        help="no scripted bot client (a hit test's target is then the host's split screen player, "
                             "--host-env HALO_NETWORK_TEST_SPLIT=1)")
    parser.add_argument("--companion-env", action="append", default=[], metavar="KEY=VALUE",
                        help="extra environment for the console's companion (test switches)")
    parser.add_argument("--host-env", action="append", default=[], metavar="KEY=VALUE",
                        help="extra environment for the OpenCE host")
    parser.add_argument("--snapshot-hz", type=float, default=None,
                        help="HALO_PS2_LINK_SNAPSHOT_HZ for the console's companion (players and self a second)")
    parser.add_argument("--pylib", type=Path, help="directory holding python-xlib, when it is not installed")
    parser.add_argument("--bridge-env", action="append", default=[], metavar="KEY=VALUE",
                        help="extra companion environment (test switches), repeatable")
    args = parser.parse_args()
    run = args.out / args.name
    if run.exists():
        sys.exit(f"{run} exists: choose another --name")
    for sub in ("shots", "rx", "host", "client", "pcsx2"):
        (run / sub).mkdir(parents=True)
    pcsx2_ini(run / "pcsx2", args.pcsx2_template)
    kill_stale(args.companion)
    procs: list[subprocess.Popen] = []
    pad = (run / "pad.jsonl").open("w")
    base = {k: v for k, v in os.environ.items() if not k.startswith("HALO_")}
    quiet = {"HALO_NULL_RENDERER": "1", "HALO_HIDDEN_WINDOW": "1", "HALO_NO_AUDIO": "1",
             "HALO_DATA_ROOT": str(args.data_root.resolve())}
    try:
        procs.append(subprocess.Popen([sys.executable, str(ROOT / "tools/ps2_telemetry_rx.py"), "--out", str(run / "rx")],
                                      stdout=(run / "rx.log").open("w"), stderr=subprocess.STDOUT))
        host_log = run / "host.log"
        procs.append(subprocess.Popen(
            [str(args.companion.resolve())], cwd=run / "host", stdout=host_log.open("w"), stderr=subprocess.STDOUT,
            env={**base, **quiet, "HOME": str(run / "host"), "XDG_RUNTIME_DIR": str(run / "host"),
                 "HALO_CONFIG_FILE": str(run / "host/config.toml"), "HALO_NETWORK_TEST": "host:bloodgulch:slayer",
                 "HALO_NETWORK_TEST_START": "150", "HALO_NETWORK_TEST_KILL": "0",
                 **dict(kv.split("=", 1) for kv in args.host_env)}))
        invite = wait_for(host_log, r"network test: invite.*?(halo://join/[0-9a-f]+)", 90)
        if not invite:
            sys.exit("the host gave no invite (host.log)")
        invite = re.search(r"halo://join/[0-9a-f]+", invite).group(0)
        if not args.no_bot:
            procs.append(subprocess.Popen(
                [str(args.companion.resolve()), invite], cwd=run / "client", stdout=(run / "client.log").open("w"),
                stderr=subprocess.STDOUT,
                env={**base, **quiet, "HOME": str(run / "client"), "XDG_RUNTIME_DIR": str(run / "client"),
                     "HALO_CONFIG_FILE": str(run / "client/config.toml"), "HALO_NETWORK_TEST": "join",
                     "HALO_NETWORK_TEST_NAME": "Bot", "HALO_TEST_INPUT": "bot:7"}))
        time.sleep(8)
        # DIRECT_ONLY: the console is offered this run's private game alone. Without it the browser lists public
        # internet servers first and the menu keys join one of them (seen 2026-11-18: a public Wizard server).
        bridge_env = {**base, "HALO_PS2_LINK_INVITE": invite, "HALO_PS2_LINK_DIRECT_MAP": "bloodgulch",
                      "HALO_PS2_LINK_DIRECT_ONLY": "1",
                      **({"HALO_PS2_LINK_SNAPSHOT_HZ": str(args.snapshot_hz)} if args.snapshot_hz else {}),
                      **dict(kv.split("=", 1) for kv in args.companion_env),
                      "HALO_PS2_LINK_LOG_CONTROL": "1", "HALO_PS2_LINK_STATS": str(run / "companion-stats.jsonl")}
        for item in args.bridge_env:
            key, _, value = item.partition("=")
            bridge_env[key] = value
        procs.append(subprocess.Popen(
            [sys.executable, str(ROOT / "tools/ps2_link_bridge.py"), "--binary", str(args.companion.resolve()),
             "--data-root", str(args.data_root), "--listen", f"0.0.0.0:{args.link_port}"],
            stdout=(run / "bridge.log").open("w"), stderr=subprocess.STDOUT, env=bridge_env))
        time.sleep(2)
        procs.append(subprocess.Popen(["Xvfb", DISPLAY, "-screen", "0", "1280x1000x24"],
                                      stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
        time.sleep(2)
        pcsx2 = os.environ.get("PCSX2", str(Path.home() / ".local/bin/pcsx2"))
        procs.append(subprocess.Popen(
            [pcsx2, "-datapath", str(run / "pcsx2"), "-nofullscreen", "-logfile", str(run / "pcsx2.log"), "--",
             str(args.iso)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True,
            env={**os.environ, "DISPLAY": DISPLAY, "APPIMAGE_EXTRACT_AND_RUN": "1", "QT_QPA_PLATFORM": "xcb"}))
        keys = Keys(DISPLAY, args.pylib)
        time.sleep(68)
        try:
            keys.script(MENU_KEYS, pad, joined_check(run / "pcsx2.log"))
        except WrongGame as error:
            sys.exit(f"stopped: {error}")
        # In game = the telemetry receiver has a LINK record (the console sends one per frame only during a match).
        for poll in range(150):
            if any('"type":"link"' in path.read_text(errors="replace") for path in (run / "rx").rglob("*.jsonl")):
                break
            time.sleep(2)
        else:
            screenshot(DISPLAY, run / "shots/poll.png", args.pylib)
            sys.exit("the console never reached the game: no LINK telemetry (shots/poll.png)")
        time.sleep(10)
        for name, tokens in (AIM_PHASES if args.phases == "aim" else PHASES):
            pad.write(json.dumps({"t": time.time(), "phase": name}) + "\n")
            screenshot(DISPLAY, run / f"shots/{name}-start.png", args.pylib)
            keys.script(tokens, pad)
        pad.write(json.dumps({"t": time.time(), "phase": "end"}) + "\n")
        screenshot(DISPLAY, run / "shots/end.png", args.pylib)
        time.sleep(3)
    finally:
        pad.close()
        for proc in reversed(procs):
            try:
                os.killpg(proc.pid, signal.SIGTERM) if proc.args and "pcsx2" in str(proc.args[0]) else proc.terminate()
            except (ProcessLookupError, PermissionError):
                pass
        time.sleep(2)
        for proc in procs:
            if proc.poll() is None:
                proc.kill()
    sessions = sorted((run / "rx").rglob("*.jsonl"), key=lambda p: p.stat().st_size)
    print(json.dumps({"run": str(run), "telemetry": str(sessions[-1]) if sessions else None}))
    return 0


if __name__ == "__main__":
    sys.exit(main())
