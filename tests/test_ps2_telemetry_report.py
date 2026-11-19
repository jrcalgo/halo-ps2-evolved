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
