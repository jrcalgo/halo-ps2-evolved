"""The PS2 browser reads the public server list through the directory process."""

from pathlib import Path
import socket
import subprocess
import sys
import threading
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

from ps2_link_bridge import (  # noqa: E402
    ServerDirectory, Stream, console_servers, h6, hello_fields, launch_refusal, listing_kept,
    load_payload, lobby_games, parse_games, scores_payload, usb_wrap)

LISTING = (
    "6c83f03800d18b623333915d7c517ce82250b61be4b3c3b13e9e627124ec18f1\t"
    "[C] Red vs Blue\tlevels\\test\\bloodgulch\\bloodgulch\t2\t10\t32\t1\t41\t12\t50\t0\t"
    "-1:Sarge\tNA-CA\tpc_linux\tdedicated\tdelta\n"
)


def test_h6_codec_matches_the_cable():
    binary = Path("/tmp/hcu-link-codec")
    build = subprocess.run(
        ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Isrc",
         "tests/hcu_link_main.c", "src/stream/hcu_link.c", "src/stream/hcu_online_predict.c",
         "-lm", "-o", str(binary)],
        cwd=ROOT, capture_output=True, text=True)
    assert build.returncode == 0, build.stdout + build.stderr
    run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True)
    assert run.returncode == 0, run.stdout + run.stderr
    assert "link-ok" in run.stdout


def test_server_identity_survives_a_resort():
    quiet = parse_games(LISTING)
    louder = LISTING.replace("\t10\t32\t", "\t30\t32\t", 1)
    second = (
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\t"
        "Other\tlevels\\test\\sidewinder\\sidewinder\t2\t12\t16\t1\t41\t12\t50\t0\t"
        "-1:Sarge\tNA-CA\tpc_linux\tdedicated\tdelta\n"
    )
    flipped = parse_games(second + louder)
    assert quiet[0]["id"] == next(row["id"] for row in flipped if row["name"] == "[C] Red vs Blue")
    assert flipped[0]["name"] == "[C] Red vs Blue"


def test_join_loads_slayer_and_refuses_campaign():
    rows = parse_games(LISTING)
    decoy = dict(rows[0])
    decoy.update(id=1001, name="DECOY", map="sidewinder", game_type="Co-op Heroic", players=4, most=16,
                 invite="hcu-coop")
    ctf = dict(rows[0])
    ctf.update(id=1002, name="FLAG", map="sidewinder", game_type="Classic CTF", players=4, most=16,
               invite="hcu-ctf")
    target = dict(rows[0])
    target.update(id=1007, name="PS2 SLAYER", players=1, most=16, invite="hcu1007")
    assert launch_refusal(target) is None
    assert launch_refusal(ctf) is None
    assert launch_refusal(decoy) == "THAT MODE IS NOT SUPPORTED"
    assert b"\x01\x00\x07hcu-ctf" in load_payload(ctf)
    directory = ServerDirectory("127.0.0.1", 0, url="", games=[decoy, target], refresh_s=60)
    directory.last_fetch = time.monotonic()
    directory.listen()
    port = directory.listen_addr[1]
    stop = threading.Event()

    def run():
        while not stop.is_set():
            directory.pump_once()

    thread = threading.Thread(target=run, daemon=True)
    thread.start()
    try:
        guest = socket.create_connection(("127.0.0.1", port), timeout=2)
        guest.settimeout(2)
        guest.sendall(usb_wrap(h6(4, target["id"].to_bytes(4, "big"), 0)))
        blob = b""
        deadline = time.time() + 2
        while time.time() < deadline and b"bloodgulch" not in blob:
            blob += guest.recv(4096)
        packets = Stream().feed(blob)
        assert any(packet[3] == 67 and b"bloodgulch" in packet for packet in packets)
        assert load_payload(target) in b"".join(packets)
        guest.sendall(usb_wrap(h6(4, decoy["id"].to_bytes(4, "big"), 1)))
        rest = b""
        deadline = time.time() + 2
        while time.time() < deadline and b"NOT SUPPORTED" not in rest:
            rest += guest.recv(4096)
        assert b"THAT MODE IS NOT SUPPORTED" in rest
        guest.close()
    finally:
        stop.set()
        thread.join(timeout=1)
        directory.close()


def test_public_feed_keeps_opence_games_this_console_can_join():
    # 24 columns, as stats.chupathingy.org/v1/games.txt?fields=24 publishes them.
    # Column 18 is the variant. A custom map and a CTF row are OpenCE too.
    text = (
        "aa\tToByZ\tbloodgulch\t2\t4\t12\t1\t24\t2\t0\t1\t\t\t\t\topence\t\tTeam Slayer\t\t\t\t\t\t\n"
        "bb\tCustom\thugeass\t2\t11\t127\t1\t24\t2\t0\t1\t\t\t\t\topence\t\tSlayer\t\t\t\t\t\t\n"
        "cc\tCTF Room\tsidewinder\t1\t8\t12\t1\t24\t2\t0\t1\t\t\t\t\topence\t\tCTF\t\t\t\t\t\t\n"
        "dd\tDelta Slayer\tbloodgulch\t2\t10\t16\t1\t24\t2\t0\t1\t\t\t\t\tdelta\t\tSlayer\t\t\t\t\t\t\n"
        "ee\tFull\tdamnation\t2\t8\t8\t1\t24\t2\t0\t1\t\t\t\t\topence\t\tSlayer\t\t\t\t\t\t\n"
    )
    rows = parse_games(text, limit=16)
    assert next(row for row in rows if row["name"] == "ToByZ")["game_type"] == "Team Slayer"
    kept = console_servers(rows)
    assert [row["name"] for row in kept] == ["CTF Room", "ToByZ"]
    assert kept[0]["map"] == "sidewinder"
    assert kept[1]["kind"] == 2 and kept[1]["map"] == "bloodgulch"
    assert not kept[0].get("invite")


def test_public_list_row_keeps_the_players_and_map():
    rows = parse_games(LISTING)
    assert rows[0]["name"] == "[C] Red vs Blue"
    assert rows[0]["map"] == "bloodgulch"
    assert rows[0]["players"] == 10
    assert rows[0]["most"] == 32
    assert rows[0]["game_type"] == "SLAYER"
    assert rows[0]["kind"] == 1


def test_directory_sends_listed_games_to_the_console():
    rows = parse_games(LISTING)
    directory = ServerDirectory("127.0.0.1", 0, url="", games=rows, refresh_s=60)
    directory.last_fetch = time.monotonic()
    directory.listen()
    port = directory.listen_addr[1]
    stop = threading.Event()

    def run():
        while not stop.is_set():
            directory.pump_once()

    thread = threading.Thread(target=run, daemon=True)
    thread.start()
    try:
        guest = socket.create_connection(("127.0.0.1", port), timeout=2)
        guest.settimeout(2)
        guest.sendall(usb_wrap(h6(1, b"\x03\x03ps2", 0)))
        blob = b""
        deadline = time.time() + 2
        while time.time() < deadline and b"Red vs Blue" not in blob:
            blob += guest.recv(4096)
        assert b"Red vs Blue" in blob
        assert b"bloodgulch" in blob
        guest.close()
        guest = socket.create_connection(("127.0.0.1", port), timeout=2)
        guest.settimeout(2)
        guest.sendall(usb_wrap(h6(1, b"\x03\x03ps2", 1)))
        again = b""
        deadline = time.time() + 2
        while time.time() < deadline and b"Red vs Blue" not in again:
            again += guest.recv(4096)
        assert b"Red vs Blue" in again
    finally:
        stop.set()
        thread.join(timeout=1)
        directory.close()


def test_lobby_join_uses_the_invite_and_resume_sends_scores():
    rows = lobby_games()
    assert [row["id"] for row in rows] == [1001, 1007]
    assert all(listing_kept(row) for row in rows)
    assert rows[0]["invite"] == ""
    directory = ServerDirectory("127.0.0.1", 0, url="", games=rows, refresh_s=60)
    directory.last_fetch = time.monotonic()
    directory.listen()
    port = directory.listen_addr[1]
    stop = threading.Event()

    def run():
        while not stop.is_set():
            directory.pump_once()

    thread = threading.Thread(target=run, daemon=True)
    thread.start()
    try:
        guest = socket.create_connection(("127.0.0.1", port), timeout=2)
        guest.settimeout(2)
        guest.sendall(usb_wrap(h6(1, b"\x03\x03ps2", 0)))
        listed = b""
        deadline = time.time() + 2
        while time.time() < deadline and b"PS2 SLAYER" not in listed:
            listed += guest.recv(4096)
        assert b"NO INVITE" in listed and b"PS2 SLAYER" in listed
        assert b"CTF" not in listed
        guest.sendall(usb_wrap(h6(4, (1001).to_bytes(4, "big"), 1)))
        refused = b""
        deadline = time.time() + 2
        while time.time() < deadline and b"NO INVITE" not in refused:
            refused += guest.recv(4096)
        assert b"THAT GAME HAS NO INVITE" in refused
        assert b"bloodgulch" not in refused
        guest.sendall(usb_wrap(h6(4, (1007).to_bytes(4, "big"), 2)))
        loaded = b""
        deadline = time.time() + 2
        while time.time() < deadline and b"hcu1007" not in loaded:
            loaded += guest.recv(4096)
        assert b"bloodgulch" in loaded
        assert load_payload(rows[1]) in loaded
        guest.close()
        time.sleep(0.05)
        guest = socket.create_connection(("127.0.0.1", port), timeout=2)
        guest.settimeout(2)
        hello = b"\x03\x03ps2\x07hcu1007"
        assert hello_fields(b"H6" + bytes((3, 1, 0, 0, 0, len(hello))) + hello)[1] == "hcu1007"
        guest.sendall(usb_wrap(h6(1, hello, 3)))
        board = b""
        deadline = time.time() + 2
        while time.time() < deadline and b"ACE" not in board:
            board += guest.recv(4096)
        assert b"ACE" in board and b"PS2" in board
        assert b"PS2 SLAYER" not in board
        assert scores_payload([
            {"name": "ACE", "score": 0, "team": 0, "local": 0, "x": 8.0, "y": 1.0, "z": 0.2},
            {"name": "PS2", "score": 0, "team": 0, "local": 1, "x": 0.0, "y": 0.0, "z": 0.0},
        ]) in board
        deadline = time.time() + 2
        while time.time() < deadline and board.count(b"ACE") < 2:
            board += guest.recv(4096)
        bumped = scores_payload([
            {"name": "ACE", "score": 2, "team": 0, "local": 0, "x": 8.0, "y": 1.0, "z": 0.2},
            {"name": "PS2", "score": 0, "team": 0, "local": 1, "x": 0.0, "y": 0.0, "z": 0.0},
        ])
        assert bumped in board
        deadline = time.time() + 2
        while time.time() < deadline and scores_payload([
            {"name": "PS2", "score": 0, "team": 0, "local": 1, "x": 0.0, "y": 0.0, "z": 0.0},
        ]) not in board:
            board += guest.recv(4096)
        left = scores_payload([
            {"name": "PS2", "score": 0, "team": 0, "local": 1, "x": 0.0, "y": 0.0, "z": 0.0},
        ])
        assert left in board
        guest.close()
    finally:
        stop.set()
        thread.join(timeout=1)
        directory.close()
