"""tools/ps2_telemetry_rx.py against a stream from the real C encoder (tests/hcu_telemetry_wire_main.c
stream mode): two sessions, a Count wrap, and injected loss, duplication and reordering."""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tests"))

import ps2_telemetry_rx as rx  # noqa: E402
from test_hcu_telemetry_wire import build  # noqa: E402

FRAME_CYCLES = 9_830_400


def encoder_stream() -> list[bytes]:
    with tempfile.TemporaryDirectory(prefix="telemetry-rx-") as temp:
        stream = Path(temp) / "stream.bin"
        subprocess.run([str(build(Path(temp))), "stream", str(stream)], check=True)
        return list(rx.read_stream(stream))


def run(datagrams: list[bytes]) -> list[dict]:
    out: list[dict] = []
    receiver = rx.Receiver(out.append)
    for datagram in datagrams:
        receiver.feed(datagram)
    receiver.close()
    return out


def frames(objects, session):
    return [o for o in objects if o.get("type") == "frame" and o["session"] == session and not o.get("late")]


def test_clean_stream_round_trips_every_record_and_unwraps_count():
    datagrams = encoder_stream()
    objects = run(datagrams)
    sessions = [o["session"] for o in objects if o.get("note") == "session"]
    assert sessions == [0x5E550000, 0x5E550001]
    for session in sessions:
        got = frames(objects, session)
        assert [f["frame"] for f in got] == list(range(1, 901))
        # Count starts just below 2^32 and wraps inside the run; unwrapped time is strictly linear.
        steps = {b["cycles"] - a["cycles"] for a, b in zip(got, got[1:])}
        assert steps == {FRAME_CYCLES}
        assert got[-1]["cycles"] > rx.WRAP
        assert got[0]["period_ms"] == round(FRAME_CYCLES / rx.CYCLES_PER_MS, 3)
        owners = [o for o in objects if o.get("type") == "owner" and o["session"] == session]
        assert len(owners) == 30
        assert owners[0]["owners"]["game_state"] == {"used": 30, "high": 31, "failures": 32, "resets": 33}
        events = [o for o in objects if o.get("type") == "event" and o["session"] == session]
        assert [e["a"] for e in events] == list(range(100, 901, 100))
    summaries = [o for o in objects if o.get("note") == "summary"]
    assert [s["gaps"] + s["duplicates"] + s["late"] for s in summaries] == [0, 0]


def test_loss_duplication_and_reordering_are_reported_not_hidden():
    datagrams = encoder_stream()
    first = [d for d in datagrams if rx.parse_datagram(d)[0]["session"] == 0x5E550000]
    second = datagrams[len(first):]
    lost = {5, 6, 40}
    damaged = [d for i, d in enumerate(first) if i not in lost]
    damaged.insert(10, damaged[9])                                       # duplicate
    damaged[20], damaged[21] = damaged[21], damaged[20]                  # swap inside the reorder window
    objects = run(damaged + second)
    summary = next(o for o in objects if o.get("note") == "summary" and o["session"] == 0x5E550000)
    assert summary["gaps"] == len(lost)
    assert summary["duplicates"] == 1
    assert summary["late"] == 0
    got = frames(objects, 0x5E550000)
    lost_frames = set()
    for i in lost:
        for kind, _count, payload in rx.parse_datagram(first[i])[1]:
            if kind == 1:
                lost_frames.add(payload[0])
    assert [f["frame"] for f in got] == [n for n in range(1, 901) if n not in lost_frames]
    assert all(b["cycles"] > a["cycles"] for a, b in zip(got, got[1:]))
    # The second session is untouched by the first one's damage.
    assert [f["frame"] for f in frames(objects, 0x5E550001)] == list(range(1, 901))


def test_garbage_is_noted_and_skipped():
    objects = run([b"no", b"XX" + bytes(30), encoder_stream()[0]])
    assert [o["error"] for o in objects if o.get("note") == "undecodable"] == ["short datagram", "bad magic"]
    assert any(o.get("type") == "frame" for o in objects)


def test_map_phase_hash_decodes_to_its_name():
    assert rx.PHASES[rx.fnv1a("map-loaded")] == "map-loaded"
    assert rx.record_object(3, (2, rx.fnv1a("map-released"), 7))["phase"] == "map-released"
