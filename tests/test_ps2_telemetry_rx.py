"""tools/ps2_telemetry_rx.py against a stream from the real C encoder (tests/hcu_telemetry_wire_main.c
stream mode): two sessions, a Count wrap, and injected loss, duplication and reordering."""
from __future__ import annotations

import json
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


def test_v2_detail_records_decode():
    probe = [0] * len(rx.PROBE_FIELDS)
    probe[rx.PROBE_FIELDS.index("frame")] = 77
    probe[rx.PROBE_FIELDS.index("build_cycles")] = int(12.5 * rx.CYCLES_PER_MS)
    decoded = rx.record_object(4, tuple(probe))
    assert decoded["frame"] == 77 and decoded["probe"]["build_ms"] == 12.5
    counters = list(range(len(rx.COUNTER_FIELDS)))
    counters[rx.COUNTER_FIELDS.index("disc_cycles")] = int(2 * rx.CYCLES_PER_MS)
    decoded = rx.record_object(5, tuple(counters))
    assert decoded["objects_drawn"] == 1 and decoded["disc_ms"] == 2.0
    flags = 1 | (2 << 1) | 0x10 | 0x20 | (1 << 8) | (9 << 16) | (1 << 24)
    decoded = rx.record_object(6, (77, flags, 255 | 128 << 8 | 2 << 16 | 2 << 24, 0xABCD))
    assert decoded["firing"] and decoded["zoom"] == 1 and decoded["vehicle"] and decoded["alive"]
    assert (decoded["views"], decoded["players"], decoded["local_players"]) == (1, 9, 1)
    assert decoded["body"] == 1.0 and decoded["ammo"] == 2 and decoded["map"] == "0000abcd"
    assert rx.record_object(6, (1, 0, 0, 0))["zoom"] is None
    spike = rx.record_object(3, (7, 1234, (3 << 24) | 40))
    assert (spike["event"], spike["frame"], spike["grew"], spike["excess_ms"]) == ("spike", 1234, "outside", 2.5)


def test_report_attributes_a_spike_to_the_phase_that_grew(tmp_path):
    import ps2_telemetry_report as report
    lines = []
    for n in range(1, 201):
        slow = n == 150
        lines.append({"type": "frame", "frame": n, "period_ms": 45.0 if slow else 33.3, "work_ms": 19.0,
                      "present_ms": 4.0, "spu_ms": 0.1, "sender_ms": 0.0})
        lines.append({"type": "probe", "frame": n, "probe": {"frame": n, "build_ms": 15.0,
                      "publication_ms": 1.0, "view_hud_ms": 2.0}})
        lines.append({"type": "context", "frame": n, "firing": slow, "players": 2})
    path = tmp_path / "s.jsonl"
    path.write_text("\n".join(json.dumps(line) for line in lines))
    result = report.summarise(report.load(path), skip=60)
    assert result["frames"] == 140 and result["late_over_34_5ms"] == 1
    [spike] = result["spikes"]
    assert spike["frame"] == 150 and spike["coarse"][0][1] == "outside"
    assert spike["grew"][0][1] == "sim" and spike["context"]["firing"] is True


def test_link_record_decodes_and_report_classifies_spikes(tmp_path):
    import ps2_telemetry_report as report
    payload = [0] * len(rx.LINK_FIELDS)
    payload[rx.LINK_FIELDS.index("frame")] = 9
    payload[rx.LINK_FIELDS.index("service_cycles")] = int(0.5 * rx.CYCLES_PER_MS)
    payload[rx.LINK_FIELDS.index("player_tables")] = 1
    decoded = rx.record_object(7, tuple(payload))
    assert decoded["frame"] == 9 and decoded["service_ms"] == 0.5 and decoded["player_tables"] == 1

    lines = []
    for n in range(1, 401):
        stall = 300 <= n < 312                     # no player table for 12 frames: a hold, frames stay 33 ms
        cost_spike, local_spike = n == 311, n == 200
        period = 60.0 if (cost_spike or local_spike) else 33.3
        lines.append({"type": "frame", "frame": n, "period_ms": period, "work_ms": 19.0 + (27.0 if cost_spike else 0.0),
                      "present_ms": 4.0})
        lines.append({"type": "probe", "frame": n, "probe": {"frame": n, "build_ms": 15.0, "publication_ms": 1.0,
                                                           "view_object_hook_ms": 30.0 if local_spike else 9.0}})
        lines.append({"type": "link", "frame": n, "player_tables": 0 if stall or n % 3 else 1,
                      "self_packets": 1 if n % 3 == 0 else 0, "world_tables": 1 if n % 9 == 0 else 0,
                      "corrections": 1 if n % 3 == 0 else 0, "correction_mm_sum": 40 if n % 3 == 0 else 0,
                      "service_ms": 0.2, "apply_ms": 27.0 if cost_spike else 0.1, "rx_bytes": 300})
    path = tmp_path / "s.jsonl"
    path.write_text("\n".join(json.dumps(line) for line in lines))
    result = report.summarise(report.load(path), skip=60)
    link = result["link"]
    assert link["interval_ms"]["player_tables"]["p50"] == 99.9
    assert link["interval_ms"]["player_tables"]["max"] > 400
    assert link["correction_mm"]["p50"] == 40
    by_frame = {s["frame"]: s for s in result["spikes"]}
    assert by_frame[200]["cause"] == "local"
    assert by_frame[311]["cause"] == "link-cost" and "player_tables" in by_frame[311]["late_streams"]
    assert link["holds"]["player_tables"] == 1


def test_link_record_remote_fields_reach_the_report():
    from ps2_telemetry_rx import LINK_FIELDS
    assert LINK_FIELDS[-4:] == ("remote_ahead", "remote_held", "remote_jerk_mm_max", "remote_raw_jerk_mm_max")


def test_stream_record_decodes_mode_signed_fields_and_addresses():
    payload = [120, 4000, 1 | 2 | (3 << 4), 0xFFFFFFFE, 118, 6, 1, 0, 2, 0, 1, 1, 1, 0xFFFFFFFF,
               0x1F4010, 0x1F4020, 0x1F8010]
    out = rx.record_object(8, tuple(payload))
    assert rx.TYPE_NAMES[8] == "stream"
    assert out["mode"] == {"file_open": True, "streamed": True, "theme_phase": 3}
    assert out["open_result"] == -2 and out["pending"] == -1
    assert out["refills"] == 6 and out["underruns"] == 1
    assert out["nax_l"] == "0x1f4010" and out["nax_l_again"] == "0x1f4020" and out["nax_r"] == "0x1f8010"
    assert "resyncs" not in out  # a record from before the ring checks still decodes


def test_stream_record_decodes_ring_checks():
    payload = [120, 4000, 3 | (3 << 4), 0, 118, 6, 0, 0, 2, 0, 1, 1, 1, 0xFFFFFFFF, 0x1F4010, 0x1F4020, 0x1FC010,
               1, 2, 0, 3, 0x1F0000, 0x1F8000, 3, 3]
    out = rx.record_object(8, tuple(payload))
    assert out["resyncs"] == 1 and out["verify_fails"] == 2 and out["upload_fails"] == 0
    assert out["upload_retries"] == 3
    assert out["lsax_l"] == "0x1f0000" and out["lsax_r"] == "0x1f8000"
    assert out["end_flag_l"] == 3 and out["end_flag_r"] == 3


def test_hud_record_names_reasons_and_keys():
    payload = [500, 18, 1, 0, 0, 0, 0, 0, 1, 0, 0, (0x1234 << 16) | 7, 1147, 0, 0]
    out = rx.record_object(11, tuple(payload))
    assert rx.TYPE_NAMES[11] == "hud"
    assert out["drawn"] == 18 and out["deferred"] == 1
    assert out["reasons"] == {"text_busy": 1}
    assert out["last_deferred_key"] == "1234:7" and out["gs_miss_chunk"] == 1147


def test_context_camera_fields_are_signed_and_optional():
    flags = 0x20 | (1 << 8)
    old = rx.record_object(6, (10, flags, 0, 0xCEA059D3))
    assert "yaw" not in old and old["alive"]
    new = rx.record_object(6, (10, flags, 0, 0xCEA059D3, (-90500) & 0xFFFFFFFF, 12000, (-1234) & 0xFFFFFFFF, 5678))
    assert new["yaw"] == -90.5 and new["pitch"] == 12.0 and new["x"] == -12.34 and new["y"] == 56.78


def _wire_enum(prefix: str) -> list[str]:
    """Field names of an HCU_TW_<prefix>_* enum in the guest's wire header, in order, without the _FIELDS count."""
    import re
    text = (ROOT / "src/stream/hcu_telemetry_wire.h").read_text()
    body = text[text.index(f"HCU_TW_{prefix}_FRAME,"):text.index(f"HCU_TW_{prefix}_FIELDS")]
    return [m.lower() for m in re.findall(rf"HCU_TW_{prefix}_([A-Z0-9_]+)", body)]


def test_objpass_and_mempress_fields_match_the_wire_header():
    assert list(rx.OBJPASS_FIELDS) == _wire_enum("OBJPASS")
    assert list(rx.MEMPRESS_FIELDS) == _wire_enum("MEMPRESS")


def test_objpass_record_decodes_cycles_as_ms():
    payload = [77] + [294912 * (i + 1) for i in range(len(rx.OBJPASS_CYCLE_FIELDS))] + [3000, 600, 40, 0]
    out = rx.record_object(12, tuple(payload))
    assert rx.TYPE_NAMES[12] == "objpass"
    assert out["frame"] == 77 and out["warm_ms"] == 1.0 and out["fx_fp_ms"] == float(len(rx.OBJPASS_CYCLE_FIELDS))
    assert out["fp_tris"] == 600 and out["ee_clip_tris"] == 40 and "warm" not in out


def test_mempress_record_decodes_by_name():
    payload = list(range(len(rx.MEMPRESS_FIELDS)))
    out = rx.record_object(13, tuple(payload))
    assert rx.TYPE_NAMES[13] == "mempress"
    assert out["frame"] == 0 and out["tex_used"] == 1 and out["spu_page_fails"] == len(rx.MEMPRESS_FIELDS) - 1
