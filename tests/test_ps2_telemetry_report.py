"""tools/ps2_telemetry_report.py HUD and view sections on a synthetic decoded session."""
import importlib.util
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("report", ROOT / "tools/ps2_telemetry_report.py")
report = importlib.util.module_from_spec(spec)
spec.loader.exec_module(report)


def session(tmp_path: Path) -> Path:
    lines = []
    for n in range(1, 121):
        yaw = (n * 3) % 360 - 180
        slow = 0 <= yaw < 45
        lines.append({"type": "frame", "frame": n, "period_ms": 66.0 if slow else 33.0, "work_ms": 20.0, "present_ms": 5.0})
        lines.append({"type": "counters", "frame": n, "triangles": 3000 if slow else 9000})
        lines.append({"type": "context", "frame": n, "yaw": float(yaw), "pitch": 0.0, "x": 1.0, "y": 2.0})
        deferred = n % 2
        lines.append({"type": "hud", "frame": n, "drawn": 18 - deferred, "deferred": deferred,
                      "reasons": {"text_busy": 1} if deferred else {}, "last_deferred_key": "0010:2",
                      "gs_miss_chunk": 1147 if n > 60 else 0, "disc_miss_chunk": 0, "disc_miss_bytes": 0})
    path = tmp_path / "s.jsonl"
    path.write_text("\n".join(json.dumps(line) for line in lines) + "\n")
    return path


def test_hud_summary_finds_the_alternating_text(tmp_path):
    frames = report.load(session(tmp_path))
    hud = report.hud_summary(frames, 0)
    assert hud["frames"] == 120 and hud["frames_deferred"] == 60
    assert hud["alternation"] > 0.95
    assert hud["reasons"] == {"text_busy": 60}
    assert hud["deferred_keys"][0] == ("0010:2", 60)
    assert hud["gs_miss_chunks"] == [(1147, 1)]


def test_view_summary_flags_a_slow_heading_with_few_triangles(tmp_path):
    frames = report.load(session(tmp_path))
    view = report.view_summary(frames, 0)
    assert view["by_sector"][0]["p50"] == 66.0
    assert view["by_sector"][180]["p50"] == 33.0
    assert view["slow_with_few_triangles"] > 0


def test_objpass_summary_names_the_part_that_grows(tmp_path):
    lines = []
    for n in range(1, 101):
        heavy = n > 75
        lines.append({"type": "frame", "frame": n, "period_ms": 55.0 if heavy else 33.0, "work_ms": 20.0, "present_ms": 5.0})
        lines.append({"type": "context", "frame": n, "yaw": 10.0 if heavy else 200.0, "pitch": 0.0, "x": 0.0, "y": 0.0})
        lines.append({"type": "objpass", "frame": n, "warm_ms": 0.1, "world_ms": 3.0, "world_draw_ms": 2.5,
                      "camo_draw_ms": 0.0, "camo_copy_ms": 0.0, "flashlight_ms": 0.0, "fx_world_ms": 0.5,
                      "decal_ms": 0.2, "fp_ms": 15.0 if heavy else 2.0, "fp_draw_ms": 14.0 if heavy else 1.5,
                      "ee_clip_ms": 12.0 if heavy else 0.0, "fx_fp_ms": 0.1, "world_tris": 3000, "fp_tris": 600,
                      "ee_clip_tris": 80 if heavy else 0, "camo_tris": 0})
    path = tmp_path / "o.jsonl"
    path.write_text("\n".join(json.dumps(line) for line in lines) + "\n")
    op = report.objpass_summary(report.load(path), 0)
    assert op["frames"] == 100
    assert op["slow_quarter_growth"][0][1] in ("fp_draw", "ee_clip")
    assert op["by_sector"][0]["ee_clip"] == 12.0 and op["by_sector"][180]["ee_clip"] == 0.0


def test_mempress_summary_ties_long_frames_to_the_full_pool(tmp_path):
    lines = []
    for n in range(1, 101):
        evict = n % 10 == 0
        lines.append({"type": "frame", "frame": n, "period_ms": 60.0 if evict else 33.0, "work_ms": 20.0, "present_ms": 5.0})
        m = dict({"type": "mempress", "frame": n, "tex_used": 900, "tex_cap": 1000, "pool_used": 4000000,
                  "pool_cap": 4170000, "pool_evictions": 2 if evict else 0, "pool_loads": 2 if evict else 0,
                  "tex_upload_bytes": 1000})
        lines.append(m)
    path = tmp_path / "m.jsonl"
    path.write_text("\n".join(json.dumps(line) for line in lines) + "\n")
    mp = report.mempress_summary(report.load(path), 0)
    pool = mp["object model pool"]
    assert pool["frames_with_events"] == 10 and pool["events"]["pool_evictions"] == 20
    assert pool["slow_share_with_events"] == 1.0 and pool["slow_share_without"] == 0.0
    assert mp["gs texture cache"]["max_fill"] == 0.9 and mp["gs texture cache"]["frames_with_events"] == 0
