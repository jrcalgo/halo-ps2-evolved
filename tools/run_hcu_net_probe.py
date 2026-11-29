#!/usr/bin/env python3
"""Run the development probe with a real TCP peer in an isolated PCSX2 profile.

Uses a private Xvfb display and stops only its own child processes. An external
ELF diagnostic run is deliberately not a packaged ISO acceptance result.
"""
from __future__ import annotations

import argparse
import configparser
import hashlib
import json
import os
from pathlib import Path
import signal
import socket
import subprocess
import threading
import time

ROOT = Path(__file__).resolve().parents[1]


def serve_h6(server: socket.socket, events: list, stop: threading.Event) -> None:
    """Answer the game directory handshake without fetching the public list."""
    import importlib.util
    spec = importlib.util.spec_from_file_location(
        "ps2_link_bridge", ROOT / "tools/ps2_link_bridge.py")
    bridge = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(bridge)
    server.settimeout(0.2)
    while not stop.is_set():
        try:
            client, addr = server.accept()
        except socket.timeout:
            continue
        with client:
            client.settimeout(0.2)
            stream = bridge.Stream()
            while not stop.is_set():
                try:
                    part = client.recv(4096)
                except socket.timeout:
                    continue
                except OSError as exc:
                    events.append({"peer": addr, "error": str(exc)})
                    break
                if not part:
                    break
                for packet in stream.feed(part):
                    if len(packet) < 4 or packet[:2] != b"H6" or packet[3] != bridge.HELLO:
                        continue
                    payload = bytes((bridge.VERSION,)) + bridge.put_str("ps2-directory")
                    try:
                        client.sendall(bridge.usb_wrap(bridge.h6(bridge.WELCOME, payload, 0)))
                    except OSError as exc:
                        events.append({"peer": addr, "error": str(exc)})
                        break
                    events.append({"peer": addr, "hello": "H6", "welcome_sent": True})


def serve_session(server: socket.socket, events: list, stop: threading.Event) -> None:
    """Controlled lobby: one uninvited row and one Slayer invite with another player."""
    import importlib.util
    spec = importlib.util.spec_from_file_location(
        "ps2_link_bridge", ROOT / "tools/ps2_link_bridge.py")
    bridge = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(bridge)
    directory = bridge.ServerDirectory("127.0.0.1", 0, url="", games=bridge.lobby_games(),
                                       refresh_s=3600)
    directory.last_fetch = time.monotonic()
    directory.server = server
    directory._stream = bridge.Stream()
    while not stop.is_set():
        directory.pump_once()
    events.append({"inputs": directory.inputs, "admitted": bool(directory.admitted)})


def serve_browser(server: socket.socket, events: list, stop: threading.Event) -> None:
    """Directory with a decoy row ahead of the Slayer row the guest must join."""
    import importlib.util
    spec = importlib.util.spec_from_file_location(
        "ps2_link_bridge", ROOT / "tools/ps2_link_bridge.py")
    bridge = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(bridge)
    games = [
        {"id": 1001, "name": "DECOY", "map": "sidewinder", "players": 4, "most": 16,
         "game_type": "CTF", "kind": 1},
        {"id": 1007, "name": "PS2 SLAYER", "map": "bloodgulch", "players": 1, "most": 16,
         "game_type": "SLAYER", "kind": 2, "invite": "hcu1007"},
    ]
    directory = bridge.ServerDirectory("127.0.0.1", 0, url="", games=games, refresh_s=3600)
    directory.server = server
    directory._stream = bridge.Stream()
    while not stop.is_set():
        directory.pump_once()
        if directory.ps2 and directory.ps2.fileno() == -1:
            break
    events.extend(getattr(directory, "events", []))


def serve(server: socket.socket, events: list, stop: threading.Event) -> None:
    server.settimeout(0.2)
    while not stop.is_set():
        try:
            client, addr = server.accept()
        except socket.timeout:
            continue
        with client:
            client.settimeout(3)
            data = b""
            try:
                while b"\n" not in data and len(data) < 64:
                    part = client.recv(64 - len(data))
                    if not part:
                        break
                    data += part
                if data != b"PS2-PROBE HELLO\n":
                    raise ValueError("unexpected probe greeting")
                # Deliberately split WELCOME; the guest must assemble it.
                client.sendall(b"PS2-PROBE ")
                time.sleep(0.01)
                client.sendall(b"WELCOME\n")
                events.append({"peer": addr, "hello": data.decode(), "welcome_sent": True})
            except (OSError, ValueError) as exc:
                events.append({"peer": addr, "error": str(exc)})


def terminate(process: subprocess.Popen) -> None:
    if process.poll() is None:
        os.killpg(process.pid, signal.SIGTERM)
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait()


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--seconds", type=float, default=45)
    parser.add_argument("--iop-interpreter", action="store_true")
    args = parser.parse_args()
    probe = json.loads((args.probe / "manifest.json").read_text())
    local = json.loads((ROOT / ".local/emulator.json").read_text())
    elf = Path(probe["elf"]["path"])
    assert hashlib.sha256(elf.read_bytes()).hexdigest() == probe["elf"]["sha256"]
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    data = out / "data"
    ini = data / "PCSX2/inis/PCSX2.ini"
    ini.parent.mkdir(parents=True)
    conf = configparser.ConfigParser(interpolation=None, strict=False)
    conf.optionxform = str
    conf.read(ROOT / "build/online-qualification/baseline/PCSX2.ini")
    settings = {
        "EmuCore": {"HostFs": "false", "EnablePINE": "false", "SaveStateOnShutdown": "false"},
        "EmuCore/CPU/Recompiler": {"EnableIOP": str(not args.iop_interpreter).lower()},
        "DEV9/Eth": {"EthEnable": "true", "EthApi": "Sockets", "EthDevice": "Auto"},
        "DEV9/Hdd": {"HddEnable": "false"},
        "Logging": {"EnableEEConsole": "true", "EnableIOPConsole": "true"},
        "MemoryCards": {"Slot1_Enable": "false", "Slot2_Enable": "false"},
        "UI": {"ConfirmShutdown": "false", "SetupWizardIncomplete": "false"},
    }
    for section, pairs in settings.items():
        if not conf.has_section(section):
            conf.add_section(section)
        for key, value in pairs.items():
            conf.set(section, key, value)
    with ini.open("w") as handle:
        conf.write(handle)
    events: list = []
    stop = threading.Event()
    with socket.socket() as server, (out / "launcher.log").open("w") as log:
        server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        server.bind((probe["config"]["HOST"], probe["config"]["PORT"]))
        server.listen(1)
        if probe.get("config", {}).get("SESSION"):
            peer = serve_session
        elif probe.get("config", {}).get("BROWSER"):
            peer = serve_browser
        elif probe.get("protocol") == "h6":
            peer = serve_h6
        else:
            peer = serve
        worker = threading.Thread(target=peer, args=(server, events, stop), daemon=True)
        worker.start()
        env = dict(os.environ, APPIMAGE_EXTRACT_AND_RUN="1", QT_QPA_PLATFORM="xcb")
        command = ["xvfb-run", "-a", "-s", "-screen 0 800x600x24", local["binary"],
                   "-batch", "-nogui", "-datapath", str(data), "-logfile", str(out / "emulator.log"),
                   "-elf", str(elf)]
        process = subprocess.Popen(command, cwd=out, env=env, stdout=log,
                                   stderr=subprocess.STDOUT, start_new_session=True)
        (out / "launch.json").write_text(json.dumps({"command": command, "pid": process.pid,
            "mode": "external ELF probe", "elf": probe["elf"]}, indent=2) + "\n")
        result = "timeout"
        try:
            deadline = time.monotonic() + args.seconds
            while process.poll() is None and time.monotonic() < deadline:
                path = out / "emulator.log"
                text = path.read_text(errors="replace") if path.exists() else ""
                passed = "HCU_NET_PROBE stage=PASS" in text
                if probe["config"].get("SESSION"):
                    passed = (
                        "HCU_NET_PROBE stage=games result=2" in text and
                        "HCU_NET_PROBE stage=refused result=1001" in text and
                        "HCU_NET_PROBE stage=load map=bloodgulch teams=0 token=hcu1007" in text and
                        "HALO_PS2_LOCAL scoreboard name=ACE score=0" in text and
                        "HALO_PS2_LOCAL scoreboard name=PS2 score=0 local=1" in text and
                        "HALO_PS2_LOCAL scoreboard name=ACE score=2" in text and
                        "HALO_PS2_LOCAL scoreboard count=1" in text and
                        "HCU_NET_PROBE stage=PASS result=1007" in text)
                elif probe["config"].get("BROWSER"):
                    passed = (
                        "HCU_NET_PROBE stage=games result=2" in text and
                        "HCU_NET_PROBE stage=join result=1007" in text and
                        "HCU_NET_PROBE stage=load map=bloodgulch teams=0" in text and
                        "HCU_NET_PROBE stage=PASS result=1007" in text)
                if passed:
                    result = "pass"
                    break
                if "R3000A Exception" in text or "HCU_NET_PROBE stage=FAIL" in text:
                    result = "guest failure"
                    break
                time.sleep(0.2)
            if process.poll() is not None:
                result = "emulator exit"
        finally:
            terminate(process)
            stop.set()
            worker.join(timeout=4)
    report = {"result": result, "hello_exchanges": events, "elf": probe["elf"],
              "iop_interpreter": args.iop_interpreter, "release_qualified": False}
    (out / "result.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2))
    raise SystemExit(0 if result == "pass" else 1)


if __name__ == "__main__":
    main()
