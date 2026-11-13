#!/usr/bin/env python3
"""One PS2 link endpoint in front of several OpenCE companions.

OpenCE hosts only accept clients of their own network version, and the
public lobby holds games of several versions at once. Each companion build
(see tools/ps2_link_bridge.py) speaks one version, so this proxy runs one
companion per version on an internal port, merges their game lists for the
console, and sends the console's join to the companion that listed the game.

The console keeps talking to a single address, as the menu and the gameplay
image expect. After a join the gameplay image reconnects with the session
token; that traffic goes to the companion that owns the session until the
console asks for the game list again.

    python3 tools/build_companions.py          # once: builds every version
    python3 tools/ps2_link_multi.py --data-root data/retail   # runs every built version
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import re
import select
import socket
import struct
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ps2_link_bridge as bridge  # noqa: E402

HELLO, LIST, JOIN, LEAVE, CONTROL = 1, 3, 4, 6, 7
WELCOME, STATUS, GAMES = 64, 65, 66
GAMES_MAX = 32
PAYLOAD_MAX = 4000
COUNT_STATUS = re.compile(rb"^\d+ GAMES$")


def unpack(packet: bytes) -> tuple[int, bytes] | None:
    if len(packet) < 8 or packet[:2] != b"H6":
        return None
    kind = packet[3]
    size = struct.unpack_from(">H", packet, 4)[0]
    if 8 + size > len(packet):
        return None
    return kind, packet[8:8 + size]


def read_str(payload: bytes, at: int) -> tuple[bytes, int]:
    if at >= len(payload):
        return b"", at
    size = payload[at]
    return payload[at + 1:at + 1 + size], at + 1 + size


def parse_games(payload: bytes) -> list[dict]:
    """Rows of a GAMES packet, each with its per-row bytes from the trailing arrays."""
    if not payload:
        return []
    count = payload[0]
    at, rows = 1, []
    for _ in range(count):
        if at + 6 > len(payload):
            return []
        game_id = struct.unpack_from(">I", payload, at)[0]
        players, most = payload[at + 4], payload[at + 5]
        at += 6
        name, at = read_str(payload, at)
        game_map, at = read_str(payload, at)
        mode, at = read_str(payload, at)
        rows.append({"id": game_id, "players": players, "most": most,
                     "name": name, "map": game_map, "mode": mode})
    rest = payload[at:]
    arrays = len(rest) // count if count else 0
    for index, row in enumerate(rows):
        row["extra"] = bytes(rest[a * count + index] for a in range(arrays))
    for row in rows:
        row["arrays"] = arrays
    return rows


def build_games(rows: list[dict]) -> bytes:
    arrays = max((row.get("arrays", 0) for row in rows), default=0)
    body = bytes((len(rows),))
    for row in rows:
        body += struct.pack(">IBB", row["id"], row["players"], row["most"])
        for key in ("name", "map", "mode"):
            body += bytes((len(row[key]),)) + row[key]
    for a in range(arrays):
        body += bytes((row["extra"][a] if a < len(row["extra"]) else 0) for row in rows)
    return body


class Companion:
    def __init__(self, version: int, binary: Path, port: int, data_root: Path | None,
                 log_dir: Path) -> None:
        self.version = version
        self.binary = binary
        self.port = port
        self.sock: socket.socket | None = None
        self.stream = bridge.Stream()
        self.seq = 0
        self.games: list[dict] = []
        self.retry_at = 0.0
        self.log = open(log_dir / f"companion_v{version}.log", "ab")
        env = os.environ.copy()
        env.update(HALO_NETWORK_TEST="ps2", HALO_NULL_RENDERER="1", HALO_HIDDEN_WINDOW="1",
                   HALO_NO_AUDIO="1", HALO_PS2_LINK_PORT=str(port))
        if data_root:
            env["HALO_DATA_ROOT"] = str(data_root.resolve())
        self.proc = subprocess.Popen([str(binary.resolve())], env=env, stdout=self.log,
                                     stderr=subprocess.STDOUT, cwd=str(binary.resolve().parent))

    def connect(self) -> bool:
        if self.sock:
            return False
        if time.monotonic() < self.retry_at or self.proc.poll() is not None:
            return False
        self.retry_at = time.monotonic() + 1.0
        try:
            sock = socket.create_connection(("127.0.0.1", self.port), timeout=1.0)
        except OSError:
            return False
        sock.setblocking(False)
        self.sock, self.stream, self.seq = sock, bridge.Stream(), 0
        return True

    def drop(self) -> None:
        if self.sock:
            self.sock.close()
        self.sock = None
        self.games = []

    def send(self, kind: int, payload: bytes) -> None:
        if not self.sock:
            return
        try:
            self.sock.sendall(bridge.usb_wrap(bridge.h6(kind, payload, self.seq)))
        except OSError:
            self.drop()
            return
        self.seq = (self.seq + 1) & 0xFFFF

    def stop(self) -> None:
        self.drop()
        if self.proc.poll() is None:
            self.proc.terminate()


class Proxy:
    def __init__(self, listen_port: int, companions: list[Companion]) -> None:
        self.companions = companions
        self.listener = socket.socket()
        self.listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.listener.bind(("0.0.0.0", listen_port))
        self.listener.listen(1)
        self.ps2: socket.socket | None = None
        self.stream = bridge.Stream()
        self.seq = 0
        self.active: Companion | None = None
        self.owner: dict[int, Companion] = {}
        self.hello = b""

    def log(self, text: str) -> None:
        print(f"ps2-link-multi: {text}", flush=True)

    def to_ps2(self, kind: int, payload: bytes = b"") -> None:
        if not self.ps2:
            return
        try:
            self.ps2.sendall(bridge.usb_wrap(bridge.h6(kind, payload, self.seq)))
        except OSError:
            self.close_ps2()
            return
        self.seq = (self.seq + 1) & 0xFFFF

    def close_ps2(self) -> None:
        if self.ps2:
            self.ps2.close()
        self.ps2 = None

    def targets(self) -> list[Companion]:
        return [self.active] if self.active else [c for c in self.companions if c.sock]

    def send_merged(self) -> None:
        rows, seen = [], set()
        self.owner = {}
        for companion in self.companions:
            for row in companion.games:
                if row["id"] in seen or len(rows) >= GAMES_MAX:
                    continue
                trial = build_games(rows + [row])
                if len(trial) > PAYLOAD_MAX:
                    continue
                seen.add(row["id"])
                rows.append(row)
                self.owner[row["id"]] = companion
        self.to_ps2(STATUS, bytes((len(f"{len(rows)} GAMES"),)) + f"{len(rows)} GAMES".encode())
        self.to_ps2(GAMES, build_games(rows))
        self.log("games sent: " + ", ".join(
            f"v{c.version}={sum(1 for r in rows if self.owner[r['id']] is c)}" for c in self.companions))

    def from_ps2(self, kind: int, payload: bytes) -> None:
        if kind == HELLO:
            _, at = read_str(payload, 0)
            token, _ = read_str(payload, at)
            self.hello = payload
            if not token:
                self.active = None
            for companion in self.targets():
                companion.send(HELLO, payload)
        elif kind == JOIN and len(payload) >= 4:
            game_id = struct.unpack_from(">I", payload)[0]
            owner = self.owner.get(game_id)
            if owner and owner.sock:
                self.active = owner
                self.log(f"join {game_id:08x} -> companion v{owner.version}")
                owner.send(JOIN, payload)
            else:
                text = b"THAT GAME IS GONE"
                self.to_ps2(STATUS, bytes((len(text),)) + text)
        elif kind == LEAVE:
            for companion in self.targets():
                companion.send(LEAVE, payload)
            self.active = None
        elif kind == LIST:
            for companion in self.targets():
                companion.send(LIST, payload)
        else:
            for companion in self.targets():
                companion.send(kind, payload)

    def from_companion(self, companion: Companion, kind: int, payload: bytes) -> None:
        if self.active and self.active is not companion:
            return
        if kind == GAMES:
            companion.games = parse_games(payload)
            if self.active is companion:
                self.active = None
            self.send_merged()
        elif kind == STATUS and COUNT_STATUS.match(payload[1:]):
            return
        elif kind == WELCOME and not self.active and companion is not self.companions[0]:
            return
        else:
            self.to_ps2(kind, payload)

    def run(self) -> None:
        self.log("listening")
        while True:
            for companion in self.companions:
                if companion.connect() and self.hello:
                    companion.send(HELLO, self.hello)
            readable = [self.listener] + ([self.ps2] if self.ps2 else []) + \
                [c.sock for c in self.companions if c.sock]
            ready, _, _ = select.select(readable, [], [], 0.25)
            for sock in ready:
                if sock is self.listener:
                    conn, addr = self.listener.accept()
                    self.close_ps2()
                    conn.setblocking(False)
                    self.ps2, self.stream, self.seq = conn, bridge.Stream(), 0
                    self.log(f"console connected from {addr[0]}")
                elif sock is self.ps2:
                    try:
                        data = sock.recv(65536)
                    except OSError:
                        data = b""
                    if not data:
                        self.log("console disconnected")
                        self.close_ps2()
                        continue
                    for packet in self.stream.feed(data):
                        parsed = unpack(packet)
                        if parsed:
                            self.from_ps2(*parsed)
                else:
                    companion = next(c for c in self.companions if c.sock is sock)
                    try:
                        data = sock.recv(65536)
                    except OSError:
                        data = b""
                    if not data:
                        self.log(f"companion v{companion.version} closed")
                        companion.drop()
                        if self.active is companion:
                            self.active = None
                        continue
                    for packet in companion.stream.feed(data):
                        parsed = unpack(packet)
                        if parsed:
                            self.from_companion(companion, *parsed)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--companion", action="append", metavar="VERSION=PATH",
                        help="an OpenCE companion build and the network version it speaks; "
                             "the first one is the primary. Without any, every build in "
                             "build/companion/v<N>/halo is used, newest first "
                             "(python3 tools/build_companions.py makes them)")
    parser.add_argument("--data-root", type=Path)
    parser.add_argument("--listen", type=int, default=6467)
    parser.add_argument("--internal-port", type=int, default=6470,
                        help="first of the companions' private ports")
    parser.add_argument("--log-dir", type=Path, default=Path("/tmp"))
    args = parser.parse_args()
    specs = args.companion
    if not specs:
        root = Path(__file__).resolve().parents[1] / "build" / "companion"
        found = sorted((int(p.parent.name[1:]), p) for p in root.glob("v[0-9]*/halo"))
        specs = [f"{version}={path}" for version, path in reversed(found)]
        if not specs:
            parser.error("no companion is built: run python3 tools/build_companions.py")
        print("ps2-link-multi: companions " + ", ".join(f"v{s.split('=')[0]}" for s in specs), flush=True)
    companions = []
    for index, spec in enumerate(specs):
        version, _, path = spec.partition("=")
        binary = Path(path)
        if not version.isdigit() or not binary.is_file():
            parser.error(f"--companion {spec}: need VERSION=PATH to a built companion")
        companions.append(Companion(int(version), binary, args.internal_port + index,
                                    args.data_root, args.log_dir))
    proxy = Proxy(args.listen, companions)
    try:
        proxy.run()
    except KeyboardInterrupt:
        pass
    finally:
        for companion in companions:
            companion.stop()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
