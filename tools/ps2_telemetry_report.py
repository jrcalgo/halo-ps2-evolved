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


MEMORY_RECORDS: list[dict] = []
SIM_SECTIONS = ("tick", "units", "ai", "players_before", "effects", "first_person", "engine", "scripts",
                "objects", "players_after", "hud", "player_effects", "particles", "contrails", "particle_systems",
                "widgets", "sound", "scenario", "raster")


def load(path: Path) -> dict[int, dict]:
    frames: dict[int, dict] = {}
    for line in path.open():
        obj = json.loads(line)
        kind = obj.get("type")
        if kind == "memory":
            MEMORY_RECORDS.append(obj)
            continue
        if kind not in ("frame", "probe", "counters", "context", "link", "sim", "hud", "objpass", "mempress") \
                or obj.get("frame") is None:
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
    link = link_summary(frames, skip)
    if link:
        classify_spikes(spikes, link)
    return {"frames": len(steady), "skipped_first": skip,
            "fps_mean": round(1000.0 / statistics.mean(periods), 2) if periods else None,
            "late_over_34_5ms": sum(p > 34.5 for p in periods), "phases": table, "spikes": spikes, "link": link}


STREAMS = ("player_tables", "self_packets", "world_tables")


def link_summary(frames: dict[int, dict], skip: int) -> dict | None:
    """Online only: how often each stream arrived (in ms, from the frames' own periods), what the link cost per frame,
    and how far the local unit was corrected. A frame's LINK record counts what arrived during that frame."""
    numbers = [n for n in sorted(frames) if n > skip and "link" in frames[n] and "frame" in frames[n]]
    if not numbers:
        return None
    clock, t = {}, 0.0
    for n in numbers:
        clock[n] = t
        t += frames[n]["frame"]["period_ms"]
    arrivals: dict[str, list[float]] = {}
    age: dict[str, dict[int, float]] = {}
    for stream in STREAMS:
        last, gaps, ages = None, [], {}
        for n in numbers:
            if last is not None:
                ages[n] = clock[n] - last
            if frames[n]["link"].get(stream):
                if last is not None:
                    gaps.append(clock[n] - last)
                last = clock[n]
        arrivals[stream] = gaps
        age[stream] = ages
    def dist(values):
        if not values:
            return None
        return {"n": len(values), "p50": round(pct(values, 0.5), 1), "p95": round(pct(values, 0.95), 1),
                "p99": round(pct(values, 0.99), 1), "max": round(max(values), 1)}
    links = [frames[n]["link"] for n in numbers]
    # A hold: a stream arrived more than twice its median interval after the previous one (the pose froze).
    holds = {}
    for stream in STREAMS:
        gaps = arrivals[stream]
        median = pct(gaps, 0.5) if gaps else 0.0
        holds[stream] = sum(g > 2 * median for g in gaps) if median else 0
    corrections = [l["correction_mm_sum"] / l["corrections"] for l in links if l.get("corrections")]
    cost = [l.get("service_ms", 0.0) + l.get("apply_ms", 0.0) for l in links]
    totals = {k: sum(l.get(k, 0) for l in links) for k in ("rx_bytes", "seq_skips", "seq_reorders", "rejected",
                                                          "send_blocked", "tx_dropped", "tx_replaced", "snaps",
                                                          "row_writes", "corrections")}
    seconds = t / 1000.0
    return {"frames": len(numbers), "seconds": round(seconds, 1),
            "rx_kbit_s": round(totals["rx_bytes"] * 8 / 1000.0 / seconds, 1) if seconds else None,
            "interval_ms": {s: dist(arrivals[s]) for s in STREAMS},
            "cost_ms": dist(cost),
            "correction_mm": dist(corrections),
            "row_write_mm_max": max((l.get("row_write_mm_max", 0) for l in links), default=0),
            # A remote player's drawn place against the latest table's (second difference a tick, per frame's max).
            "remote_jerk_mm": dist([l["remote_jerk_mm_max"] for l in links if "remote_jerk_mm_max" in l]),
            "remote_raw_jerk_mm": dist([l["remote_raw_jerk_mm_max"] for l in links if "remote_raw_jerk_mm_max" in l]),
            "remote_ahead": sum(l.get("remote_ahead", 0) for l in links),
            "remote_held": sum(l.get("remote_held", 0) for l in links),
            "totals": totals, "holds": holds,
            "_age": age,
            "_cost": {n: frames[n]["link"].get("service_ms", 0.0) + frames[n]["link"].get("apply_ms", 0.0)
                      for n in numbers}}


def classify_spikes(spikes: list[dict], link: dict) -> None:
    """A late packet never makes a frame longer (the console draws the pose it has: the player sees a hold, counted
    in link["holds"]). A long frame is local work, the link's own processing, or both: link-cost when the frame's
    service + apply time is at least 2 ms over its median. late_streams names streams that were late at that frame."""
    medians = {s: (link["interval_ms"][s] or {}).get("p50") for s in STREAMS}
    cost_median = (link["cost_ms"] or {}).get("p50", 0.0)
    for spike in spikes:
        late = [s for s in STREAMS if medians[s] and link["_age"][s].get(spike["frame"], 0.0) > 2 * medians[s]]
        cost = link["_cost"].get(spike["frame"], 0.0)
        link_cost = cost - cost_median >= 2.0
        local = any(ms >= 2.0 for ms, _name in spike["grew"])
        spike["late_streams"] = late
        spike["link_cost_ms"] = round(cost, 2)
        spike["cause"] = ("both" if link_cost and local else "link-cost" if link_cost else
                          "local" if local else "unclear")


def sim_and_memory(frames: dict[int, dict], skip: int) -> None:
    """SIM: each simulation section's ms per frame (game_tick's parts, then game_frame's); MEMORY: each game-state
    group's live count at its last report and its highest, against its maximum, plus the EE heap."""
    sims = [frames[n]["sim"] for n in sorted(frames) if n > skip and "sim" in frames[n]]
    if sims:
        print(f"\nsimulation sections, ms per frame (n {len(sims)})")
        print(f"{'section':<17}{'median':>9}{'p95':>9}{'p99':>9}{'max':>9}")
        for name in SIM_SECTIONS:
            values = [s.get(name, 0.0) for s in sims]
            print(f"{name:<17}{pct(values, 0.5):>9.2f}{pct(values, 0.95):>9.2f}{pct(values, 0.99):>9.2f}{max(values):>9.2f}")
        ticks = [s.get("ticks", 0) for s in sims]
        print(f"ticks per frame: median {pct(ticks, 0.5)} max {max(ticks)}")
    if MEMORY_RECORDS:
        groups: dict[str, dict] = {}
        for record in MEMORY_RECORDS:
            for row in record["rows"]:
                g = groups.setdefault(row["name"], {"high": 0, **row})
                g.update(row)
                g["high"] = max(g["high"], row.get("used", row["used_bytes"]))
        last = MEMORY_RECORDS[-1]
        print(f"\nmemory (last of {len(MEMORY_RECORDS)} records): EE heap in use {last['heap_used']} free {last['heap_free']}"
              f" arena {last['heap_arena']}")
        print(f"{'group':<28}{'now':>9}{'high':>9}{'max':>9}{'bytes now':>11}{'bytes cap':>11}")
        for name, g in sorted(groups.items(), key=lambda kv: -kv[1]["capacity_bytes"]):
            now = g.get("used", g["used_bytes"])
            cap = g.get("maximum", g["capacity_bytes"])
            print(f"{name[:27]:<28}{now:>9}{g['high']:>9}{cap:>9}{g['used_bytes']:>11}{g['capacity_bytes']:>11}")


def hud_summary(frames: dict[int, dict], skip: int) -> dict | None:
    """HUD records: deferrals by reason, the alternating pattern, drops in the drawn count, and the HUD textures that
    missed the GS texture cache or the RAM chunk cache most often."""
    huds = [frames[n]["hud"] for n in sorted(frames) if n > skip and "hud" in frames[n]]
    if not huds:
        return None
    reasons: dict[str, int] = {}
    keys: dict[str, int] = {}
    for h in huds:
        for name, count in h.get("reasons", {}).items():
            reasons[name] = reasons.get(name, 0) + count
        if h["deferred"] and h.get("last_deferred_key"):
            keys[h["last_deferred_key"]] = keys.get(h["last_deferred_key"], 0) + 1
    deferred = [1 if h["deferred"] else 0 for h in huds]
    flips = sum(1 for a, b in zip(deferred, deferred[1:]) if a != b)
    drops = [huds[i]["frame"] for i in range(1, len(huds)) if huds[i - 1]["drawn"] - huds[i]["drawn"] >= 3]
    gs_changes: dict[int, int] = {}
    disc: dict[int, int] = {}
    for a, b in zip(huds, huds[1:]):
        if b["gs_miss_chunk"] != a["gs_miss_chunk"]:
            gs_changes[b["gs_miss_chunk"]] = gs_changes.get(b["gs_miss_chunk"], 0) + 1
        if b["disc_miss_chunk"] != a["disc_miss_chunk"] or b["disc_miss_bytes"] != a["disc_miss_bytes"]:
            disc[b["disc_miss_chunk"]] = b["disc_miss_bytes"]
    return {"frames": len(huds), "frames_deferred": sum(deferred), "deferred_total": sum(h["deferred"] for h in huds),
            "alternation": round(flips / max(1, len(huds) - 1), 3), "reasons": reasons,
            "deferred_keys": sorted(keys.items(), key=lambda kv: -kv[1])[:6], "drawn_drops": len(drops),
            "drawn_drop_frames": drops[:12], "drawn_median": pct([h["drawn"] for h in huds], 0.5),
            "gs_miss_chunks": sorted(gs_changes.items(), key=lambda kv: -kv[1])[:6], "disc_miss_chunks": disc}


def view_summary(frames: dict[int, dict], skip: int) -> dict | None:
    """Frame time by camera heading (45 degree sectors) and by heading and triangles drawn; the slowest views."""
    rows = []
    for n in sorted(frames):
        e = frames[n]
        c, f = e.get("context") or {}, e.get("frame")
        if n <= skip or not f or "yaw" not in c:
            continue
        rows.append((c["yaw"], c["pitch"], c["x"], c["y"], f["period_ms"], (e.get("counters") or {}).get("triangles", 0)))
    if not rows:
        return None
    sectors = {}
    for yaw, _pitch, _x, _y, period, tris in rows:
        sector = int(((yaw + 22.5) % 360) // 45) * 45
        sectors.setdefault(sector, []).append((period, tris))
    by_sector = {s: {"n": len(v), "p50": round(pct([p for p, _ in v], 0.5), 1), "p95": round(pct([p for p, _ in v], 0.95), 1),
                     "tris_p50": pct([t for _, t in v], 0.5)} for s, v in sorted(sectors.items())}
    slow_low = [r for r in rows if r[4] > 50.0 and r[5] < 4000]
    worst = sorted(rows, key=lambda r: -r[4])[:8]
    return {"by_sector": by_sector,
            "slow_with_few_triangles": len(slow_low),
            "worst": [{"yaw": r[0], "pitch": r[1], "x": r[2], "y": r[3], "period_ms": round(r[4], 1), "triangles": r[5]}
                      for r in worst]}


OBJPASS_PARTS = ("warm", "world_draw", "camo_draw", "camo_copy", "world_setup", "flashlight", "fx_world", "decal",
                 "fp_draw", "ee_clip", "fp_setup", "fx_fp")


def objpass_parts(o: dict) -> dict[str, float]:
    """One OBJPASS record as disjoint parts (ms): world setup is world less its draws and the camo copy, first-person
    setup is fp less its draws; ee_clip and decal are parts of fp_draw and fx_world."""
    parts = {k: o.get(k + "_ms", 0.0) for k in ("warm", "world_draw", "camo_draw", "camo_copy", "flashlight",
                                                 "fx_world", "decal", "fp_draw", "ee_clip", "fx_fp")}
    parts["world_setup"] = max(0.0, o.get("world_ms", 0.0) - parts["world_draw"] - parts["camo_draw"] - parts["camo_copy"])
    parts["fp_setup"] = max(0.0, o.get("fp_ms", 0.0) - parts["fp_draw"])
    return parts


def objpass_summary(frames: dict[int, dict], skip: int) -> dict | None:
    """Object pass by part: median and p95 of each, the parts that grow most in the slowest quarter of frames, and the
    parts by camera heading."""
    rows = []
    for n in sorted(frames):
        e = frames[n]
        if n <= skip or "objpass" not in e:
            continue
        o = e["objpass"]
        yaw = (e.get("context") or {}).get("yaw")
        rows.append((objpass_parts(o), sum(objpass_parts(o)[k] for k in OBJPASS_PARTS if k not in ("ee_clip", "decal")),
                     yaw, o))
    if not rows:
        return None
    parts = {k: {"p50": round(pct([r[0][k] for r in rows], 0.5), 2), "p95": round(pct([r[0][k] for r in rows], 0.95), 2)}
             for k in OBJPASS_PARTS}
    totals = sorted(r[1] for r in rows)
    cut = totals[int(len(totals) * 0.75)] if totals else 0.0
    slow = [r for r in rows if r[1] >= cut]
    fast = [r for r in rows if r[1] < cut] or rows
    growth = sorted(((round(pct([r[0][k] for r in slow], 0.5) - pct([r[0][k] for r in fast], 0.5), 2), k)
                     for k in OBJPASS_PARTS), reverse=True)[:5]
    sectors: dict[int, list] = {}
    for p, total, yaw, _o in rows:
        if yaw is None:
            continue
        sectors.setdefault(int(((yaw + 22.5) % 360) // 45) * 45, []).append((p, total))
    by_sector = {sec: {"n": len(v), "total": round(pct([t for _, t in v], 0.5), 1),
                       **{k: round(pct([p[k] for p, _ in v], 0.5), 1) for k in ("world_draw", "world_setup", "camo_draw",
                                                                             "fx_world", "decal", "fp_draw", "ee_clip",
                                                                             "fx_fp")}}
                 for sec, v in sorted(sectors.items())}
    tris = {k: pct([r[3].get(k, 0) for r in rows], 0.5) for k in ("world_tris", "fp_tris", "ee_clip_tris", "camo_tris")}
    return {"frames": len(rows), "total_p50": round(pct(totals, 0.5), 2), "total_p95": round(pct(totals, 0.95), 2),
            "parts": parts, "slow_quarter_growth": growth, "by_sector": by_sector, "triangles_p50": tris}


MEMPRESS_POOLS = (  # (name, used field, capacity field, event fields)
    ("gs texture cache", "tex_used", "tex_cap", ("tex_misses", "tex_evictions", "tex_deferred", "tex_failed")),
    ("geometry chain", "geom_used", "geom_cap", ("chain_failures",)),
    ("upload chain", "upload_used", "upload_cap", ()),
    ("object model pool", "pool_used", "pool_cap", ("pool_loads", "pool_evictions", "pool_misses", "pool_refusals",
                                                    "pool_keys_refused")),
    ("hud chunk cache", "hudc_used", "hudc_cap", ("hudc_stores",)),
    ("fx source pool", "fxsrc_head", "fxsrc_cap", ("fxsrc_stores",)),
    ("snapshot bank", None, None, ("snap_rejects", "snap_overflows")),
    ("spu sample memory", None, None, ("spu_page_ins", "spu_evictions", "spu_page_fails")),
)


def mempress_summary(frames: dict[int, dict], skip: int, slow_ms: float = 36.0) -> dict | None:
    """Each cache and pool: fill (p50, max, against capacity), its events over the session, the frames with events,
    and how often those frames ran long compared with frames without (which pool's pressure costs frame time)."""
    rows = [(frames[n]["mempress"], (frames[n].get("frame") or {}).get("period_ms"))
            for n in sorted(frames) if n > skip and "mempress" in frames[n]]
    if not rows:
        return None
    out = {}
    for name, used, cap, events in MEMPRESS_POOLS:
        d: dict = {}
        if used:
            levels = [m.get(used, 0) for m, _ in rows]
            capacity = max(m.get(cap, 0) for m, _ in rows)
            d.update({"capacity": capacity, "p50": pct(levels, 0.5), "max": max(levels),
                      "max_fill": round(max(levels) / capacity, 3) if capacity else None})
        hit = [(m, p) for m, p in rows if any(m.get(k, 0) for k in events)]
        miss = [(m, p) for m, p in rows if not any(m.get(k, 0) for k in events)]
        def slow_share(group):
            periods = [p for _, p in group if p is not None]
            return round(sum(1 for p in periods if p > slow_ms) / len(periods), 3) if periods else None
        d["events"] = {k: sum(m.get(k, 0) for m, _ in rows) for k in events}
        d["frames_with_events"] = len(hit)
        d["slow_share_with_events"] = slow_share(hit)
        d["slow_share_without"] = slow_share(miss)
        if hit:
            d["period_p50_with_events"] = round(pct([p for _, p in hit if p is not None] or [0.0], 0.5), 1)
        out[name] = d
    out["_frames"] = len(rows)
    out["_tex_upload_bytes_p95"] = pct([m.get("tex_upload_bytes", 0) for m, _ in rows], 0.95)
    return out


def objpass_and_memory_pressure(frames: dict[int, dict], skip: int) -> None:
    op = objpass_summary(frames, skip)
    if op:
        print(f"\nobject pass: {op['frames']} frames, total p50 {op['total_p50']} p95 {op['total_p95']} ms  "
              f"triangles p50 {op['triangles_p50']}")
        print(f"  {'part':<12}{'p50':>8}{'p95':>8}  (ms; ee_clip is inside fp_draw, decal inside fx_world)")
        for k, d in op["parts"].items():
            print(f"  {k:<12}{d['p50']:>8}{d['p95']:>8}")
        print(f"  grows most in the slowest quarter (ms, part): {op['slow_quarter_growth']}")
        if op["by_sector"]:
            keys = ("total", "world_draw", "world_setup", "camo_draw", "fx_world", "decal", "fp_draw", "ee_clip", "fx_fp")
            print("  by heading " + " ".join(f"{k:>11}" for k in ("n",) + keys))
            for sec, d in op["by_sector"].items():
                print(f"  {sec:>10} " + " ".join(f"{d[k]:>11}" for k in ("n",) + keys))
    mp = mempress_summary(frames, skip)
    if mp:
        print(f"\nmemory pressure: {mp.pop('_frames')} frames, texture upload bytes/frame p95 {mp.pop('_tex_upload_bytes_p95')}")
        for name, d in mp.items():
            fill = (f"used p50 {d['p50']} max {d['max']} of {d['capacity']} ({d['max_fill']})" if "capacity" in d else "")
            print(f"  {name:<18} {fill}")
            print(f"  {'':<18} events {d['events']} in {d['frames_with_events']} frames; frames over 36 ms: "
                  f"{d['slow_share_with_events']} with events, {d['slow_share_without']} without")


def hud_and_view(frames: dict[int, dict], skip: int) -> None:
    hud = hud_summary(frames, skip)
    if hud:
        print(f"\nHUD: {hud['frames']} frames, deferred in {hud['frames_deferred']} ({hud['deferred_total']} requests), "
              f"alternation {hud['alternation']}, drawn median {hud['drawn_median']}, drops of 3+ {hud['drawn_drops']}")
        print(f"  reasons {hud['reasons']}")
        print(f"  deferred elements (tag:bitmap, frames) {hud['deferred_keys']}")
        print(f"  GS cache misses by chunk {hud['gs_miss_chunks']}  disc misses {hud['disc_miss_chunks']}")
        if hud["drawn_drop_frames"]:
            print(f"  drop frames {hud['drawn_drop_frames']}")
    view = view_summary(frames, skip)
    if view:
        print("\nview: frame ms by heading (sector start, degrees)")
        for sector, d in view["by_sector"].items():
            print(f"  {sector:>4}  n {d['n']:>5}  p50 {d['p50']:>6}  p95 {d['p95']:>6}  triangles p50 {d['tris_p50']}")
        print(f"  frames over 50 ms with under 4000 triangles: {view['slow_with_few_triangles']}")
        for w in view["worst"]:
            print(f"  worst {w}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("session", type=Path)
    parser.add_argument("--skip-frames", type=int, default=60, help="ignore the first frames after a load")
    parser.add_argument("--spikes", type=int, default=20, help="spikes to print (worst first)")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    frames = load(args.session)
    report = summarise(frames, args.skip_frames)
    if args.json:
        if report.get("link"):
            report["link"].pop("_age", None)
            report["link"].pop("_cost", None)
        print(json.dumps(report, indent=1))
        return 0
    print(f"frames {report['frames']} (first {args.skip_frames} skipped)  mean FPS {report['fps_mean']}  "
          f"over 34.5 ms: {report['late_over_34_5ms']}")
    print(f"{'phase':<12}{'n':>7}{'median':>9}{'p95':>9}{'p99':>9}{'max':>9}  (ms)")
    for row in report["phases"]:
        print(f"{row['phase']:<12}{row['n']:>7}{row['median_ms']:>9.2f}{row['p95_ms']:>9.2f}"
              f"{row['p99_ms']:>9.2f}{row['max_ms']:>9.2f}")
    link = report.get("link")
    if link:
        print(f"\nlink: {link['frames']} frames, {link['seconds']} s, {link['rx_kbit_s']} kbit/s received")
        for stream, d in link["interval_ms"].items():
            if d:
                print(f"  {stream:<14} interval ms p50 {d['p50']} p95 {d['p95']} p99 {d['p99']} max {d['max']} (n {d['n']})")
        if link["cost_ms"]:
            c = link["cost_ms"]
            print(f"  link cost ms/frame p50 {c['p50']} p95 {c['p95']} p99 {c['p99']} max {c['max']}")
        if link["correction_mm"]:
            c = link["correction_mm"]
            print(f"  correction mm p50 {c['p50']} p95 {c['p95']} p99 {c['p99']} max {c['max']}")
        print(f"  totals {link['totals']}  row-write max mm {link['row_write_mm_max']}")
        def fmt(d):
            return f"p50 {d['p50']} p95 {d['p95']} p99 {d['p99']} max {d['max']}" if d else "-"
        if link.get("remote_jerk_mm"):
            print(f"  remote jerk mm drawn {fmt(link['remote_jerk_mm'])}  latest table {fmt(link['remote_raw_jerk_mm'])}"
                  f"  ticks carried {link['remote_ahead']} held {link['remote_held']}")
        print(f"  holds (stream later than 2x its median interval) {link['holds']}")
        causes = {}
        for spike in report["spikes"]:
            causes[spike.get("cause")] = causes.get(spike.get("cause"), 0) + 1
        print(f"  spike causes {causes}")
    sim_and_memory(frames, args.skip_frames)
    hud_and_view(frames, args.skip_frames)
    objpass_and_memory_pressure(frames, args.skip_frames)
    worst = sorted(report["spikes"], key=lambda s: -s["period_ms"])[:args.spikes]
    print(f"\nspikes over 36 ms: {len(report['spikes'])} (worst {len(worst)} shown)")
    for spike in worst:
        grew = ", ".join(f"{name} +{ms}" for ms, name in spike["grew"]) or "no phase above its median"
        coarse = spike["coarse"][0][1] if spike["coarse"] else "?"
        cause = f" {spike['cause']}{spike['late_streams']}" if "cause" in spike else ""
        print(f"  frame {spike['frame']:>6} {spike['period_ms']:6.1f} ms  [{coarse}]{cause} {grew}  "
              f"ctx={spike['context']} counts={spike['counts']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
