#!/usr/bin/env python3
"""Compatibility launcher for the Linux OpenCE PS2 companion.

The old Python directory remains available only as an explicit test fixture.
It cannot join or mirror a real OpenCE match.
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import select
import socket
import struct
import threading
import time
import urllib.error
import urllib.request
import zlib

DATATYPE = 0x48
VERSION = 3
HELLO, LIST, JOIN, CONTROL = 1, 3, 4, 7
WELCOME, STATUS, GAMES, LOAD, SCORES = 64, 65, 66, 67, 73
INSTALLED_MAPS = {
    "beavercreek", "sidewinder", "damnation", "ratrace", "prisoner", "hangemhigh",
    "chillout", "carousel", "boardingaction", "bloodgulch", "wizard", "putput",
    "longest",
}
DEFAULT_LIST = "https://stats.chupathingy.org/v1/games.txt?fields=24&coop=1"
ENGINES = {1: "CTF", 2: "SLAYER", 3: "ODDBALL", 4: "KING", 5: "RACE", 6: "BOMB"}


def h6(kind: int, payload: bytes, sequence: int) -> bytes:
    return b"H6" + bytes((VERSION, kind)) + struct.pack(">HH", len(payload), sequence & 0xFFFF) + payload


def usb_wrap(packet: bytes) -> bytes:
    body = b"DMA@" + struct.pack(">I", (DATATYPE << 24) | len(packet)) + packet
    if len(packet) % 2:
        body += b"\0"
    return body + b"CMPH"


def put_str(text: str) -> bytes:
    raw = text.encode("ascii", "replace")[:31]
    return bytes((len(raw),)) + raw


def map_folder(raw: str) -> str:
    name = raw.replace("/", "\\").split("\\")[-1].lower()
    return name.split("@", 1)[0]


def parse_games(text: str, limit: int = 32) -> list[dict]:
    rows = []
    for line in text.splitlines():
        if not line.strip():
            continue
        parts = line.split("\t")
        if len(parts) < 6:
            continue
        try:
            players = int(parts[4])
            most = int(parts[5])
        except ValueError:
            continue
        engine = 0
        try:
            engine = int(parts[3])
        except (ValueError, IndexError):
            engine = 0
        # Column 18 is the variant name (Slayer, Team Slayer, CTF, …). The
        # engine number alone calls every slayer-family game SLAYER.
        variant = parts[17].strip() if len(parts) > 17 else ""
        game_type = variant or ENGINES.get(engine, "GAME")
        protocol = {field.strip().lower() for field in parts[12:]}
        if "delta" in protocol:
            kind = 1
        elif "opence" in protocol or "opence_server" in protocol:
            kind = 2
        else:
            kind = 255
        rows.append({
            "name": parts[1].strip() or "SERVER",
            "map": map_folder(parts[2]),
            "players": max(0, min(players, 255)),
            "most": max(1, min(most, 255)),
            "game_type": game_type,
            "kind": kind,
        })
    rows.sort(key=lambda row: (-row["players"], row["name"], row["map"]))
    for row in rows[:limit]:
        # The id follows the server, not its place in the sorted list.
        row["id"] = 1000 + (zlib.crc32(f"{row['name']}\n{row['map']}".encode()) & 0x00FFFFFF)
    return rows[:limit]


def port_mode(mode: str, has_teams: bool = False) -> tuple[str, int] | None:
    """Retail type this cart can start, and whether that game uses teams.

    OpenCE hosts slayer under other names (SWAT, infection, gun game). Co-op
    and campaign are not on the cart.
    """
    text = str(mode or "").upper()
    if not text or "CO-OP" in text or "COOP" in text or "CAMPAIGN" in text:
        return None
    teamish = has_teams or "TEAM" in text
    if "CTF" in text:
        return "CTF", 1
    if "RACE" in text:
        return "RACE", 1 if teamish else 0
    if "ODDBALL" in text:
        return "ODDBALL", 1 if teamish else 0
    if "KING" in text or "KOTH" in text or "HILL" in text:
        return "KING", 1 if teamish else 0
    if "INFECT" in text or "ZOMBIE" in text:
        return "TEAM SLAYER", 1
    if "LONE WOLF" in text or "LONEWOLF" in text:
        return "SLAYER", 0
    if any(token in text for token in ("SLAY", "SWAT", "GUN GAME", "GUNGAME", "SNIPER", "MARKSM", "FFA")):
        return ("TEAM SLAYER" if teamish else "SLAYER"), (1 if teamish else 0)
    return None


def launch_refusal(game: dict) -> str | None:
    mode = str(game.get("game_type", "")).upper()
    if mode == "NOT ON CART":
        return "THAT MAP IS NOT ON THE CART"
    if mode == "CLOSED":
        return "THAT GAME IS CLOSED"
    if mode == "PASSWORD":
        return "THAT GAME NEEDS A PASSWORD"
    if game.get("map") not in INSTALLED_MAPS:
        return "THAT MAP IS NOT ON THE CART"
    if port_mode(mode, bool(game.get("teams"))) is None:
        return "THAT MODE IS NOT SUPPORTED"
    if int(game.get("players", 0)) >= int(game.get("most", 1)):
        return "THAT GAME IS FULL"
    return None


def load_payload(game: dict) -> bytes:
    parsed = port_mode(str(game.get("game_type", "")), bool(game.get("teams")))
    teams = parsed[1] if parsed else 0
    body = put_str(str(game["map"])) + put_str(str(game["game_type"])) + bytes((teams, 0))
    invite = str(game.get("invite") or "")
    if invite:
        body += put_str(invite)
    return body


def read_str(buf: bytes, at: int) -> tuple[str, int]:
    if at >= len(buf):
        return "", at
    size = buf[at]
    if at + 1 + size > len(buf):
        return "", at
    return buf[at + 1:at + 1 + size].decode("ascii", "replace"), at + 1 + size


def hello_fields(packet: bytes) -> tuple[str, str]:
    """HELLO is a version byte, the build name, then an optional resume token."""
    name, at = read_str(packet, 9)
    token, _at = read_str(packet, at)
    return name, token


def scores_payload(roster: list[dict]) -> bytes:
    body = bytes((len(roster),))
    for row in roster:
        body += put_str(str(row.get("name") or "PLAYER"))
        body += struct.pack(">i", int(row.get("score", 0)))
        body += bytes((int(row.get("team", 0)) & 0xFF, 1 if row.get("local") else 0))
        body += struct.pack(">fff", float(row.get("x", 0.0)), float(row.get("y", 0.0)),
                            float(row.get("z", 0.0)))
    return body


def listing_kept(row: dict) -> bool:
    return (row.get("map") in INSTALLED_MAPS and
            port_mode(str(row.get("game_type", "")), bool(row.get("teams"))) is not None)


def console_servers(rows: list[dict], limit: int = 32) -> list[dict]:
    """OpenCE games this console can enter: an installed map, a retail mode
    or a slayer variant, and a free slot. Custom maps, co-op, and delta
    servers stay off the browser."""
    kept = []
    for row in rows:
        if row.get("kind") != 2 or not listing_kept(row):
            continue
        if int(row.get("players", 0)) >= int(row.get("most", 1)):
            continue
        kept.append(row)
    kept.sort(key=lambda row: (-row["players"], row["name"], row["map"]))
    return kept[:limit]


def join_invite(game: dict) -> str | None:
    """Admit one lobby row. An empty invite is ignored, the same gate as
    p2p_join_invite, and no map is loaded."""
    invite = str(game.get("invite") or "")
    return invite or None


def lobby_games() -> list[dict]:
    """Scripted protocol fixture. It is not a joined OpenCE game."""
    raw = [
        {"id": 1008, "name": "COOP DECOY", "map": "sidewinder", "players": 4, "most": 16,
         "game_type": "Co-op Heroic", "kind": 1, "invite": "hcu-coop"},
        {"id": 1001, "name": "NO INVITE", "map": "sidewinder", "players": 2, "most": 16,
         "game_type": "SLAYER", "kind": 2, "invite": ""},
        {"id": 1007, "name": "PS2 SLAYER", "map": "bloodgulch", "players": 1, "most": 16,
         "game_type": "SLAYER", "kind": 2, "invite": "hcu1007", "scripted": True,
         "roster": [{"name": "ACE", "score": 0, "team": 0, "local": 0,
                     "x": 8.0, "y": 1.0, "z": 0.2}]},
    ]
    return [row for row in raw if listing_kept(row)]


def fetch_games(url: str, timeout: float = 8.0) -> list[dict]:
    request = urllib.request.Request(url, headers={"User-Agent": "haloce-ps2-directory"})
    with urllib.request.urlopen(request, timeout=timeout) as response:
        text = response.read().decode("utf-8", "replace")
    return console_servers(parse_games(text, limit=512))


def games_payload(rows: list[dict]) -> bytes:
    body = bytes((len(rows),))
    for row in rows:
        body += struct.pack(">IBB", row["id"], row["players"], row["most"])
        body += put_str(row["name"]) + put_str(row["map"]) + put_str(row["game_type"])
    body += bytes(row["kind"] if row["kind"] <= 3 else 255 for row in rows)
    return body


class Stream:
    def __init__(self) -> None:
        self.buf = bytearray()

    def feed(self, data: bytes) -> list[bytes]:
        self.buf += data
        out = []
        while True:
            start = self.buf.find(b"DMA@")
            if start < 0:
                del self.buf[: max(0, len(self.buf) - 3)]
                return out
            del self.buf[:start]
            if len(self.buf) < 8:
                return out
            header = struct.unpack_from(">I", self.buf, 4)[0]
            size = header & 0xFFFFFF
            if header >> 24 != DATATYPE or size < 8 or size > 4104:
                del self.buf[:4]
                continue
            if len(self.buf) < 8 + size + 4:
                return out
            if self.buf[8 + size:8 + size + 4] == b"CMPH":
                end = 8 + size + 4
            elif size % 2 and len(self.buf) >= 8 + size + 5 and self.buf[8 + size + 1:8 + size + 5] == b"CMPH":
                end = 8 + size + 5
            else:
                del self.buf[:4]
                continue
            out.append(bytes(self.buf[8:8 + size]))
            del self.buf[:end]


class ServerDirectory:
    """Answers the PS2 browser from the public game list."""

    def __init__(self, listen_host: str, listen_port: int, url: str = DEFAULT_LIST,
                 games: list[dict] | None = None, refresh_s: float = 5.0) -> None:
        self.listen_addr = (listen_host, listen_port)
        self.url = url
        self.games = list(games or [])
        self.refresh_s = refresh_s
        self.server: socket.socket | None = None
        self.ps2: socket.socket | None = None
        self.seq = 0
        self.last_fetch = 0.0
        self.status = "LOOKING FOR GAMES"
        self.stop = threading.Event()
        self._stream = Stream()
        self.admitted = None
        self.base_roster: list[dict] = []
        self.resume_at = 0.0
        self.score_phase = 0
        self.scripted = False
        self.inputs = 0

    def refresh(self) -> None:
        if not self.url:
            self.last_fetch = time.monotonic()
            return
        try:
            self.games = fetch_games(self.url)
            self.status = f"{len(self.games)} GAMES" if self.games else "NO GAMES LISTED"
        except (OSError, TimeoutError, urllib.error.URLError):
            if not self.games:
                self.status = "THE SERVER LIST DID NOT ANSWER"
        self.last_fetch = time.monotonic()

    def send(self, kind: int, payload: bytes = b"") -> None:
        if not self.ps2:
            return
        self.ps2.sendall(usb_wrap(h6(kind, payload, self.seq)))
        self.seq = (self.seq + 1) & 0xFFFF

    def send_games(self) -> None:
        self.send(STATUS, put_str(self.status))
        self.send(GAMES, games_payload(self.games))

    def begin_resume(self) -> None:
        roster = [dict(row) for row in self.base_roster]
        roster.append({"name": "PS2", "score": 0, "team": 0, "local": 1, "x": 0.0, "y": 0.0, "z": 0.0})
        assert self.admitted is not None
        self.admitted["roster"] = roster
        self.resume_at = time.monotonic()
        self.score_phase = 0
        self.send(WELCOME, bytes((VERSION,)) + put_str("ps2-directory"))
        self.send(SCORES, scores_payload(roster))

    def admit(self, game: dict) -> None:
        invite = join_invite(game)
        if not invite:
            self.send(STATUS, put_str("THAT GAME HAS NO INVITE"))
            return
        refusal = launch_refusal(game)
        if refusal:
            self.send(STATUS, put_str(refusal))
            return
        others = [dict(row) for row in game.get("roster") or []]
        self.base_roster = others
        self.scripted = bool(game.get("scripted"))
        self.admitted = {"token": invite, "id": game["id"], "roster": others}
        self.resume_at = 0.0
        self.score_phase = 0
        self.send(LOAD, load_payload(game))

    def advance_session(self) -> None:
        if not self.scripted or not self.admitted or not self.resume_at or not self.ps2:
            return
        age = time.monotonic() - self.resume_at
        roster = self.admitted["roster"]
        if self.score_phase == 0 and age >= 0.45:
            for row in roster:
                if row["name"] == "ACE":
                    row["score"] = 2
            self.score_phase = 1
            self.send(SCORES, scores_payload(roster))
        elif self.score_phase == 1 and age >= 0.9:
            self.admitted["roster"] = [row for row in roster if row["name"] != "ACE"]
            self.score_phase = 2
            self.send(SCORES, scores_payload(self.admitted["roster"]))

    def on_packet(self, packet: bytes) -> None:
        if len(packet) < 4 or packet[:2] != b"H6" or packet[2] != VERSION:
            return
        kind = packet[3]
        if kind == HELLO:
            _name, token = hello_fields(packet)
            if self.admitted and token == self.admitted["token"]:
                self.begin_resume()
                return
            self.send(WELCOME, bytes((VERSION,)) + put_str("ps2-directory"))
            self.send_games()
        elif kind == LIST:
            if self.admitted:
                return
            self.refresh()
            self.send_games()
        elif kind == JOIN and len(packet) >= 12:
            game_id = struct.unpack_from(">I", packet, 8)[0]
            game = next((row for row in self.games if row["id"] == game_id), None)
            if game is None:
                self.send(STATUS, put_str("THAT GAME IS GONE"))
                return
            self.admit(game)
        elif kind == CONTROL:
            self.inputs += 1

    def listen(self) -> None:
        server = socket.socket()
        server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        server.bind(self.listen_addr)
        server.listen(1)
        server.setblocking(False)
        self.server = server
        self.listen_addr = server.getsockname()

    def pump_once(self) -> None:
        assert self.server
        if self.ps2 and not self.admitted and time.monotonic() - self.last_fetch >= self.refresh_s:
            previous = [(row["name"], row["players"]) for row in self.games]
            self.refresh()
            if [(row["name"], row["players"]) for row in self.games] != previous:
                self.send_games()
        self.advance_session()
        readable = [self.server] + ([self.ps2] if self.ps2 else [])
        ready, _, _ = select.select(readable, [], [], 0.05)
        for sock in ready:
            if sock is self.server:
                try:
                    client, _ = self.server.accept()
                except BlockingIOError:
                    continue
                client.settimeout(1.0)
                if self.ps2:
                    self.ps2.close()
                    self.resume_at = 0.0
                    self.score_phase = 0
                self.ps2 = client
                self._stream = Stream()
                continue
            try:
                data = sock.recv(65536)
            except (BlockingIOError, TimeoutError):
                continue
            except ConnectionResetError:
                data = b""
            if not data:
                if sock is self.ps2:
                    self.ps2.close()
                    self.ps2 = None
                    self.resume_at = 0.0
                    self.score_phase = 0
                continue
            for packet in self._stream.feed(data):
                self.on_packet(packet)

    def serve(self) -> None:
        self.refresh()
        self.listen()
        while not self.stop.is_set():
            self.pump_once()

    def close(self) -> None:
        self.stop.set()
        for sock in (self.ps2, self.server):
            if sock:
                try:
                    sock.close()
                except OSError:
                    pass


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--legacy-directory", action="store_true",
                        help="run the old listing-only directory for protocol tests")
    parser.add_argument("--data-root", type=Path,
                        help="OpenCE data root containing maps/ (native companion)")
    parser.add_argument("--binary", type=Path,
                        help="built Linux OpenCE client (native companion)")
    parser.add_argument("--listen", default="0.0.0.0:6467")
    parser.add_argument("--list-url", default=DEFAULT_LIST)
    parser.add_argument("--refresh", type=float, default=5.0)
    parser.add_argument("--session", action="store_true",
                        help="serve a scripted protocol fixture with no real game join")
    args = parser.parse_args()
    if not args.legacy_directory and not args.session:
        binary = args.binary or (Path(__file__).resolve().parents[1] /
                                  "submodules/halo-ce-universal/build/linux/halo")
        if not binary.is_file():
            parser.error(f"OpenCE companion is not built: {binary}")
        env = os.environ.copy()
        env["HALO_NETWORK_TEST"] = "ps2"
        env["HALO_NULL_RENDERER"] = "1"
        env["HALO_HIDDEN_WINDOW"] = "1"
        # The companion is only a server for the console: no sound device, no window.
        env["HALO_NO_AUDIO"] = "1"
        try:
            host, port_text = args.listen.rsplit(":", 1)
            port = int(port_text)
        except ValueError:
            parser.error("--listen must be HOST:PORT")
        if host != "0.0.0.0" or not (1 <= port <= 65535):
            parser.error("native companion listens on 0.0.0.0 and needs a valid port")
        env["HALO_PS2_LINK_PORT"] = str(port)
        if args.data_root:
            if not (args.data_root / "maps").is_dir():
                parser.error(f"OpenCE data root has no maps/: {args.data_root}")
            env["HALO_DATA_ROOT"] = str(args.data_root.resolve())
        os.execve(str(binary.resolve()), [str(binary.resolve())], env)
    host, port = args.listen.rsplit(":", 1)
    games = lobby_games() if args.session else None
    directory = ServerDirectory(host, int(port), "" if args.session else args.list_url,
                                games=games, refresh_s=args.refresh)
    print(f"ps2-server-directory listen={args.listen} "
          f"list={'lobby' if args.session else args.list_url}", flush=True)
    try:
        directory.serve()
    except KeyboardInterrupt:
        pass
    finally:
        directory.close()


if __name__ == "__main__":
    main()
