#!/usr/bin/env python3
"""Summarise a decoded telemetry session (the .jsonl tools/ps2_telemetry_rx.py writes).

    python3 tools/ps2_telemetry_report.py SESSION.jsonl [--skip-frames 60] [--spikes 20] [--json]

Joins each frame's FRAME, PROBE, COUNTERS and CONTEXT records by frame number, then prints:
  - the frame-time distribution and how much of the frame each phase takes (median, p95, p99);
  - for every frame over 36 ms (the guest always sends those), which phases grew against their median,
    and what the player was doing (firing, zoom, vehicle, players) plus the work counts that frame.

Phases. FRAME splits the frame into work (frame start to video_present), present (the vsync sleep) and outside
(the rest: the simulation tick and snapshot publication, which run between render ticks). PROBE splits work
into views (build), GS wait, video wait and submit, and views into visibility, clip, sort, world, objects, HUD,
overlay and other. `sim` is outside minus publication.
"""
from __future__ import annotations

import argparse
import json
import statistics
import sys
from pathlib import Path

PHASES = (
    # name, source, key
    ("period", "frame", "period_ms"),
    ("work", "frame", "work_ms"),
    ("present", "frame", "present_ms"),
    ("outside", "derived", "outside_ms"),
    ("sim", "derived", "sim_ms"),
    ("publication", "probe", "publication_ms"),
    ("views", "probe", "build_ms"),
    ("gs_wait", "probe", "gs_wait_ms"),
    ("video_wait", "probe", "video_wait_ms"),
    ("submit", "probe", "submit_ms"),
    ("visibility", "probe", "view_visibility_ms"),
    ("clip", "probe", "view_clip_gather_ms"),
    ("sort", "probe", "view_material_sort_ms"),
    ("world", "probe", "view_world_emit_ms"),
    ("objects", "probe", "view_object_hook_ms"),
    ("hud", "probe", "view_hud_ms"),
    ("overlay", "probe", "view_overlay_ms"),
    ("view_other", "probe", "view_other_ms"),
    ("gif_wait", "probe", "gif_wait_ms"),
    ("upload", "probe", "upload_submit_ms"),
    ("bitmap_read", "probe", "bitmap_source_read_ms"),
    ("obj_load", "probe", "obj_load_ms"),
    ("spu", "frame", "spu_ms"),
    ("disc", "counters", "disc_ms"),
    ("telemetry", "frame", "sender_ms"),
)
# Phases nested inside another one: not ranked against their parent when attributing a spike.
LEAVES = ("present", "sim", "publication", "gs_wait", "video_wait", "submit", "visibility", "clip", "sort",
          "world", "objects", "hud", "overlay", "view_other", "upload", "bitmap_read", "obj_load", "spu", "disc")
COUNTS = ("objects_drawn", "triangles", "fx_drawn", "snap_effects", "snap_fx_requests", "snap_particle_roots",
          "model_misses", "texture_misses", "voices_active", "voices_refused", "disc_bytes")


def load(path: Path) -> dict[int, dict]:
    frames: dict[int, dict] = {}
    for line in path.open():
        obj = json.loads(line)
        kind = obj.get("type")
        if kind not in ("frame", "probe", "counters", "context") or obj.get("frame") is None:
            continue
        entry = frames.setdefault(obj["frame"], {})
        entry[kind] = obj["probe"] if kind == "probe" else obj
    for entry in frames.values():
        frame = entry.get("frame")
        if not frame:
            continue
        outside = max(0.0, frame["period_ms"] - frame["work_ms"] - frame["present_ms"])
        derived = {"outside_ms": outside}
        probe = entry.get("probe")
        if probe and "publication_ms" in probe:
            derived["sim_ms"] = max(0.0, outside - probe["publication_ms"])
        entry["derived"] = derived
    return frames


def value(entry: dict, source: str, key: str):
    record = entry.get(source)
    return None if record is None else record.get(key)


def pct(values: list[float], q: float) -> float:
    ordered = sorted(values)
    return ordered[min(len(ordered) - 1, int(len(ordered) * q))]


def summarise(frames: dict[int, dict], skip: int) -> dict:
    steady = [frames[n] for n in sorted(frames) if n > skip and "frame" in frames[n]]
    medians: dict[str, float] = {}
    table = []
    for name, source, key in PHASES:
        values = [v for v in (value(e, source, key) for e in steady) if v is not None]
        if not values:
            continue
        medians[name] = statistics.median(values)
        table.append({"phase": name, "n": len(values), "median_ms": round(medians[name], 3),
                      "p95_ms": round(pct(values, 0.95), 3), "p99_ms": round(pct(values, 0.99), 3),
                      "max_ms": round(max(values), 3)})
    spikes = []
    for entry in steady:
        frame = entry["frame"]
        if frame["period_ms"] <= 36.0:
            continue
        grew = []
        for name, source, key in PHASES:
            v = value(entry, source, key)
            if v is None or name not in LEAVES and name not in ("work", "outside", "views"):
                continue
            if name in medians and v - medians[name] >= 0.5:
                grew.append((round(v - medians[name], 2), name))
        grew.sort(reverse=True)
        leaves = [g for g in grew if g[1] in LEAVES][:4]
        context = entry.get("context") or {}
        counters = entry.get("counters") or {}
        spikes.append({"frame": frame["frame"], "period_ms": frame["period_ms"],
                       "coarse": [g for g in grew if g[1] in ("work", "outside", "present")][:1],
                       "grew": leaves,
                       "context": {k: context[k] for k in ("firing", "zoom", "vehicle", "alive", "players", "views")
                                   if k in context},
                       "counts": {k: counters[k] for k in COUNTS if counters.get(k)}})
    periods = [e["frame"]["period_ms"] for e in steady]
    return {"frames": len(steady), "skipped_first": skip,
            "fps_mean": round(1000.0 / statistics.mean(periods), 2) if periods else None,
            "late_over_34_5ms": sum(p > 34.5 for p in periods), "phases": table, "spikes": spikes}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("session", type=Path)
    parser.add_argument("--skip-frames", type=int, default=60, help="ignore the first frames after a load")
    parser.add_argument("--spikes", type=int, default=20, help="spikes to print (worst first)")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    report = summarise(load(args.session), args.skip_frames)
    if args.json:
        print(json.dumps(report, indent=1))
        return 0
    print(f"frames {report['frames']} (first {args.skip_frames} skipped)  mean FPS {report['fps_mean']}  "
          f"over 34.5 ms: {report['late_over_34_5ms']}")
    print(f"{'phase':<12}{'n':>7}{'median':>9}{'p95':>9}{'p99':>9}{'max':>9}  (ms)")
    for row in report["phases"]:
        print(f"{row['phase']:<12}{row['n']:>7}{row['median_ms']:>9.2f}{row['p95_ms']:>9.2f}"
              f"{row['p99_ms']:>9.2f}{row['max_ms']:>9.2f}")
    worst = sorted(report["spikes"], key=lambda s: -s["period_ms"])[:args.spikes]
    print(f"\nspikes over 36 ms: {len(report['spikes'])} (worst {len(worst)} shown)")
    for spike in worst:
        grew = ", ".join(f"{name} +{ms}" for ms, name in spike["grew"]) or "no phase above its median"
        coarse = spike["coarse"][0][1] if spike["coarse"] else "?"
        print(f"  frame {spike['frame']:>6} {spike['period_ms']:6.1f} ms  [{coarse}] {grew}  "
              f"ctx={spike['context']} counts={spike['counts']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
