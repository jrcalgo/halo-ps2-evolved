#!/usr/bin/env python3
"""Receive and decode the PS2 guest's binary telemetry (src/stream/hcu_telemetry.c).

Live:   python3 tools/ps2_telemetry_rx.py [--bind 0.0.0.0] [--port 18195] [--out build/telemetry]
File:   python3 tools/ps2_telemetry_rx.py --file STREAM [--out DIR]
        STREAM holds datagrams each prefixed by its length (u16 little-endian): the host test's
        stream and the memory-card dump (mc0:/HALOPS2/TELEM.BIN after its 16-byte header) use it.

Per session (a new id per console boot) it writes <out>/<date>/<session>.bin (raw datagrams, the source
of truth, length-prefixed as above) and <session>.jsonl (one object per record, plus gap/late/dup notes).
Live mode prints a summary each second. Wire format: src/stream/hcu_telemetry_wire.h.
"""
from __future__ import annotations

import argparse
import datetime as _dt
import json
import re
import socket
import struct
import sys
import time
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CLOCK_HZ = 294_912_000
CYCLES_PER_MS = CLOCK_HZ / 1000.0
WRAP = 1 << 32
HEADER = struct.Struct("<2sBBIII")
RECORD_HEAD = struct.Struct("<BBI")
VERSIONS = (1, 2)
REORDER_WINDOW = 8

FRAME_FIELDS = ("frame", "period", "work", "present", "spu", "spu_max", "sender", "flags")
OWNER_NAMES = ("game_state", "object_pool", "actor_pool", "widget_pool", "dynamic_sim", "tags", "bsp",
               "render_chunks", "render_texture", "decoded_asset_residency", "gs_window", "gs_texture",
               "streaming", "scratch", "dma", "audio_requests")
OWNER_FIELDS = ("used", "high", "failures", "resets")
EVENT_NAMES = {1: "boot", 2: "map", 3: "net", 4: "fault", 5: "shutdown", 6: "cost", 7: "spike", 8: "pad"}
TYPE_NAMES = {1: "frame", 2: "owner", 3: "event", 4: "probe", 5: "counters", 6: "context", 7: "link", 8: "stream", 9: "sim", 10: "memory", 11: "hud",
              12: "objpass", 13: "mempress"}
def _memory_names() -> dict[int, str]:
    """Game-state group names by FNV-1a hash, from the literal names the engine source gives game_state_data_new and
    game_state_memory_pool_new (the MEMORY record carries only the hash)."""
    import pathlib
    source = pathlib.Path(__file__).resolve().parent.parent / "submodules/halo-ce-universal/source"
    names: dict[int, str] = {}
    for path in source.rglob("*.c") if source.is_dir() else ():
        for match in re.finditer(r'game_state_(?:data|memory_pool)_new\(\s*"([^"]+)"', path.read_text(errors="replace")):
            names[fnv1a(match.group(1)[:32])] = match.group(1)
    return names


MEMORY_NAMES: dict[int, str] = {}
SIM_FIELDS = ("frame", "tick", "units", "ai", "players_before", "effects", "first_person", "engine", "scripts",
              "objects", "players_after", "hud", "player_effects", "particles", "contrails", "particle_systems",
              "widgets", "sound", "scenario", "raster", "ticks")
STREAM_FIELDS = ("frame", "menu_ms", "mode", "open_result", "ticks", "refills", "underruns", "read_fails", "pieces",
                 "silent_halves", "queued", "playing", "last_half", "pending", "nax_l", "nax_l_again", "nax_r",
                 "resyncs", "verify_fails", "upload_fails", "upload_retries", "lsax_l", "lsax_r", "end_flag_l",
                 "end_flag_r")
LINK_FIELDS = ("frame", "rx_bytes", "packets", "player_tables", "self_packets", "world_tables", "sound_packets",
               "control_tables", "rejected", "seq_skips", "seq_reorders", "send_blocked", "tx_dropped", "tx_replaced",
               "tx_depth_max", "service_cycles", "apply_cycles", "corrections", "correction_mm_sum",
               "correction_mm_max", "snaps", "row_writes", "row_write_mm_max", "remote_ahead", "remote_held",
               "remote_jerk_mm_max", "remote_raw_jerk_mm_max")
SPIKE_PHASES = {1: "work", 2: "present", 3: "outside"}
COUNTER_FIELDS = ("frame", "objects_drawn", "triangles", "fx_drawn", "effects_selected", "model_misses",
                  "texture_misses", "voices_active", "voices_refused", "disc_bytes", "disc_cycles",
                  "snap_objects", "snap_effects", "snap_decals", "snap_fx_requests", "snap_particle_roots",
                  "snap_fx_dropped", "far_standins", "world_lod_level")
CONTEXT_FIELDS = ("frame", "flags", "vitals", "map", "yaw_mdeg", "pitch_mdeg", "x_cm", "y_cm")
HUD_DEFER_REASONS = ("radar_capacity", "radar_other", "radar_unbracketed", "quad_space", "leases", "text_busy",
                     "text_capacity", "texture_cache")
HUD_FIELDS = ("frame", "drawn", "deferred", *HUD_DEFER_REASONS, "last_deferred_key", "gs_miss_chunk",
              "disc_miss_chunk", "disc_miss_bytes")
# OBJPASS: EE cycles per part of the object pass (decoded as ms), then triangle counts. See hcu_telemetry_wire.h.
OBJPASS_CYCLE_FIELDS = ("warm", "world", "world_draw", "camo_draw", "camo_copy", "flashlight", "fx_world", "decal",
                        "fp", "fp_draw", "ee_clip", "fx_fp")
OBJPASS_FIELDS = ("frame", *OBJPASS_CYCLE_FIELDS, "world_tris", "fp_tris", "ee_clip_tris", "camo_tris")
MEMPRESS_FIELDS = ("frame", "tex_used", "tex_cap", "tex_misses", "tex_evictions", "tex_deferred", "tex_failed",
                   "tex_upload_bytes", "geom_used", "geom_cap", "geom_high", "upload_used", "upload_cap",
                   "chain_failures", "pool_used", "pool_cap", "pool_loads", "pool_evictions", "pool_misses",
                   "pool_refusals", "pool_keys_refused", "hudc_used", "hudc_cap", "hudc_stores", "fxsrc_head",
                   "fxsrc_cap", "fxsrc_stores", "snap_rejects", "snap_overflows", "spu_page_ins", "spu_evictions",
                   "spu_page_fails")


def _probe_fields() -> tuple[str, ...]:
    """hcu_c3_frame_probe's u32 fields in order, read from the header the guest compiled against."""
    text = (ROOT / "src/stream/hcu_c3_phase_probe.h").read_text()
    body = text[text.index("typedef struct hcu_c3_frame_probe {"):text.index("} hcu_c3_frame_probe;")]
    names: list[str] = []
    for match in re.finditer(r"uint32_t ([^;]+);", body):
        for item in match.group(1).split(","):
            item = item.strip()
            array = re.match(r"(\w+)\[(\d+)\]", item)
            names.extend(f"{array.group(1)}{i}" for i in range(int(array.group(2)))) if array else names.append(item)
    return tuple(names)


PROBE_FIELDS = _probe_fields()


def fnv1a(text: str) -> int:
    value = 2166136261
    for byte in text.encode():
        value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return value


PHASES = {fnv1a(name): name for name in ("map-empty", "map-loaded", "map-released", "bound", "before-shell",
                                           "after-shell", "shutdown")}


class DecodeError(ValueError):
    pass


def parse_datagram(data: bytes) -> tuple[dict, list[tuple[int, int, tuple[int, ...]]]]:
    """Header dict and records as (type, ee_count, payload words)."""
    if len(data) < HEADER.size:
        raise DecodeError("short datagram")
    magic, version, flags, session, seq, dropped = HEADER.unpack_from(data)
    if magic != b"TH":
        raise DecodeError("bad magic")
    if version not in VERSIONS:
        raise DecodeError(f"unsupported version {version}")
    records = []
    at = HEADER.size
    while at < len(data):
        if at + RECORD_HEAD.size > len(data):
            raise DecodeError("truncated record head")
        kind, words, count = RECORD_HEAD.unpack_from(data, at)
        at += RECORD_HEAD.size
        end = at + words * 4
        if end > len(data):
            raise DecodeError("truncated record payload")
        records.append((kind, count, struct.unpack_from(f"<{words}I", data, at)))
        at = end
    return {"flags": flags, "session": session, "seq": seq, "ring_dropped": dropped}, records


def record_object(kind: int, payload: tuple[int, ...]) -> dict:
    if kind == 1:
        out = dict(zip(FRAME_FIELDS, payload))
        for key in ("period", "work", "present", "spu", "spu_max", "sender"):
            if key in out:
                out[key + "_ms"] = round(out[key] / CYCLES_PER_MS, 3)
        if "flags" in out:
            out["decimation"] = 1 << (out["flags"] & 0xFF)
            out["net_up"] = bool(out["flags"] & 0x100)
            out["spike"] = bool(out["flags"] & 0x200)
        return out
    if kind == 2:
        rows = [payload[i:i + len(OWNER_FIELDS)] for i in range(0, len(payload), len(OWNER_FIELDS))]
        return {"owners": {name: dict(zip(OWNER_FIELDS, row)) for name, row in zip(OWNER_NAMES, rows)}}
    if kind == 3 and len(payload) >= 3:
        code, a, b = payload[:3]
        out = {"event": EVENT_NAMES.get(code, f"code-{code}"), "a": a, "b": b}
        if code == 2:
            out["phase"] = PHASES.get(a, f"{a:08x}")
            out["cycle"] = b
        if code == 7:
            out["frame"] = a
            out["grew"] = SPIKE_PHASES.get(b >> 24, f"phase-{b >> 24}")
            out["excess_ms"] = (b & 0xFFFFFF) / 16.0
        if code == 8:
            out["pad"] = {1: "outage", 2: "recovered", 3: "removed"}.get(a >> 24, f"kind-{a >> 24}")
            out["polls"] = a & 0xFFFFFF
            out["pad_state"] = b
        return out
    if kind == 4:
        out = dict(zip(PROBE_FIELDS, payload))
        for key in [k for k in out if k.endswith("_cycles") or re.fullmatch(r"view_cycles\d", k)]:
            out[key.replace("_cycles", "") + "_ms"] = round(out.pop(key) / CYCLES_PER_MS, 3)
        return {"probe": out, "frame": out.get("frame")}
    if kind == 5:
        out = dict(zip(COUNTER_FIELDS, payload))
        if "disc_cycles" in out:
            out["disc_ms"] = round(out.pop("disc_cycles") / CYCLES_PER_MS, 3)
        return out
    if kind == 7:
        out = dict(zip(LINK_FIELDS, payload))
        for key in ("service_cycles", "apply_cycles"):
            if key in out:
                out[key.replace("_cycles", "_ms")] = round(out.pop(key) / CYCLES_PER_MS, 3)
        return out
    if kind == 9:
        out = dict(zip(SIM_FIELDS, payload))
        return {k: (v if k in ("frame", "ticks") else round(v / CYCLES_PER_MS, 3)) for k, v in out.items()}
    if kind == 10 and len(payload) >= 6:
        frame, first, total, heap_used, heap_free, heap_arena = payload[:6]
        rows = []
        for i in range(6, len(payload) - 2, 3):
            name_hash, used, cap = payload[i:i + 3]
            if cap & 0x80000000:
                rows.append({"name": MEMORY_NAMES.get(name_hash, f"{name_hash:08x}"), "pool": True,
                             "used_bytes": used, "capacity_bytes": cap & 0x7FFFFFFF})
            else:
                size, maximum = cap >> 15, cap & 0x7FFF
                rows.append({"name": MEMORY_NAMES.get(name_hash, f"{name_hash:08x}"), "pool": False,
                             "used": used, "maximum": maximum, "element_size": size,
                             "used_bytes": used * size, "capacity_bytes": maximum * size})
        return {"frame": frame, "first_row": first, "total_rows": total, "heap_used": heap_used,
                "heap_free": heap_free, "heap_arena": heap_arena, "rows": rows}
    if kind == 8:
        out = dict(zip(STREAM_FIELDS, payload))
        mode = out.get("mode", 0)
        out["mode"] = {"file_open": bool(mode & 1), "streamed": bool(mode & 2), "theme_phase": mode >> 4}
        for key in ("open_result", "pending"):
            if key in out and out[key] >= 0x80000000:
                out[key] -= 1 << 32
        for key in ("nax_l", "nax_l_again", "nax_r", "lsax_l", "lsax_r"):
            if key in out:
                out[key] = f"{out[key]:#08x}"
        return out
    if kind == 12:
        out = dict(zip(OBJPASS_FIELDS, payload))
        for key in OBJPASS_CYCLE_FIELDS:
            if key in out:
                out[key + "_ms"] = round(out.pop(key) / 294912.0, 3)
        return out
    if kind == 13:
        return dict(zip(MEMPRESS_FIELDS, payload))
    if kind == 11:
        out = dict(zip(HUD_FIELDS, payload))
        out["reasons"] = {k: out.pop(k) for k in HUD_DEFER_REASONS if k in out and out[k]}
        if "last_deferred_key" in out:
            key = out["last_deferred_key"]
            out["last_deferred_key"] = None if key == 0xFFFFFFFF else f"{key >> 16:04x}:{key & 0xFFFF}"
        return out
    if kind == 6 and len(payload) >= 4:
        _frame, flags, vitals, map_hash = payload[:4]
        camera = {}
        if len(payload) >= 8:
            signed = [v - (1 << 32) if v >= 0x80000000 else v for v in payload[4:8]]
            camera = {"yaw": round(signed[0] / 1000, 1), "pitch": round(signed[1] / 1000, 1),
                      "x": round(signed[2] / 100, 2), "y": round(signed[3] / 100, 2)}
        return {**camera, "frame": _frame, "firing": bool(flags & 1), "zoom": ((flags >> 1) & 7) - 1 if flags & 0xE else None,
                "vehicle": bool(flags & 0x10), "alive": bool(flags & 0x20), "unit_trigger": bool(flags & 0x40),
                "zoom_button": bool(flags & 0x80), "grenade_button": bool(flags & 0x1000), "views": (flags >> 8) & 0xF,
                "players": (flags >> 16) & 0xFF, "local_players": flags >> 24,
                "body": round((vitals & 0xFF) / 255, 3), "shield": round(((vitals >> 8) & 0xFF) / 255, 3),
                "ammo": (vitals >> 16) & 0xFF, "map": f"{map_hash:08x}"}
    return {"payload": list(payload)}


@dataclass
class Session:
    session: int
    expected: int | None = None
    pending: dict = field(default_factory=dict)
    delivered: set = field(default_factory=set)
    last_count: int | None = None
    wraps: int = 0
    last_host: float | None = None
    datagrams: int = 0
    gaps: int = 0
    late: int = 0
    duplicates: int = 0
    ring_dropped: int = 0
    frames: int = 0
    worst_period_ms: float = 0.0


class Receiver:
    """Orders datagrams per session, unwraps Count, and emits JSON objects through `emit`."""

    def __init__(self, emit, raw=None):
        self.emit = emit
        self.raw = raw
        self.current: Session | None = None
        self.sessions: dict[int, Session] = {}

    def feed(self, data: bytes, host_time: float | None = None) -> None:
        try:
            header, records = parse_datagram(data)
        except DecodeError as error:
            self.emit({"note": "undecodable", "error": str(error), "bytes": len(data)})
            return
        state = self.sessions.get(header["session"])
        if state is None:
            if self.current is not None:
                self.finish(self.current)
            state = Session(header["session"])
            self.sessions[header["session"]] = state
            self.current = state
            self.emit({"note": "session", "session": header["session"]})
        if self.raw:
            self.raw(state.session, data)
        seq = header["seq"]
        if seq in state.delivered or seq in state.pending:
            state.duplicates += 1
            self.emit({"note": "duplicate", "session": state.session, "seq": seq})
            return
        if state.expected is not None and seq < state.expected:
            state.late += 1
            state.delivered.add(seq)
            self.emit({"note": "late", "session": state.session, "seq": seq, "records": len(records)})
            for kind, count, payload in records:
                self.emit({"session": state.session, "seq": seq, "late": True,
                           "type": TYPE_NAMES.get(kind, kind), "raw_count": count, **record_object(kind, payload)})
            return
        state.pending[seq] = (header, records, host_time)
        if state.expected is None:
            state.expected = seq
        self._drain(state, force=False)

    def _drain(self, state: Session, force: bool) -> None:
        while state.pending:
            if state.expected in state.pending:
                header, records, host_time = state.pending.pop(state.expected)
                self._deliver(state, header, records, host_time)
                state.expected += 1
                continue
            if not force and len(state.pending) <= REORDER_WINDOW:
                return
            following = min(state.pending)
            missing = following - state.expected
            state.gaps += missing
            self.emit({"note": "gap", "session": state.session, "from_seq": state.expected, "missing": missing})
            state.expected = following

    def _unwrap(self, state: Session, count: int, host_time: float | None) -> int:
        if state.last_count is None:
            state.last_count = count
            state.last_host = host_time
            return count
        delta = (count - state.last_count) % WRAP
        if host_time is not None and state.last_host is not None:
            # Silence longer than a wrap (cable out): the host clock says how many wraps went by.
            extra = round(((host_time - state.last_host) * CLOCK_HZ - delta) / WRAP)
            if extra > 0:
                state.wraps += extra
        if count < state.last_count and delta < WRAP // 2:
            state.wraps += 1
        state.last_count = count
        if host_time is not None:
            state.last_host = host_time
        return state.wraps * WRAP + count

    def _deliver(self, state: Session, header: dict, records, host_time) -> None:
        state.delivered.add(header["seq"])
        state.datagrams += 1
        if header["ring_dropped"] > state.ring_dropped:
            self.emit({"note": "ring-dropped", "session": state.session, "seq": header["seq"],
                       "records": header["ring_dropped"] - state.ring_dropped})
            state.ring_dropped = header["ring_dropped"]
        for kind, count, payload in records:
            cycles = self._unwrap(state, count, host_time)
            obj = record_object(kind, payload)
            if kind == 1:
                state.frames += 1
                state.worst_period_ms = max(state.worst_period_ms, obj.get("period_ms", 0.0))
            self.emit({"session": state.session, "seq": header["seq"], "type": TYPE_NAMES.get(kind, kind),
                       "cycles": cycles, "ms": round(cycles / CYCLES_PER_MS, 3), **obj})

    def finish(self, state: Session) -> None:
        self._drain(state, force=True)
        self.emit({"note": "summary", "session": state.session, "datagrams": state.datagrams, "gaps": state.gaps,
                   "late": state.late, "duplicates": state.duplicates, "ring_dropped": state.ring_dropped,
                   "frames": state.frames, "worst_period_ms": round(state.worst_period_ms, 3)})

    def close(self) -> None:
        if self.current is not None:
            self.finish(self.current)
            self.current = None


def read_stream(path: Path):
    data = path.read_bytes()
    at = 0
    while at + 2 <= len(data):
        (length,) = struct.unpack_from("<H", data, at)
        at += 2
        if length == 0 or at + length > len(data):
            break
        yield data[at:at + length]
        at += length


class SessionFiles:
    def __init__(self, out: Path):
        self.dir = out / _dt.date.today().isoformat()
        self.dir.mkdir(parents=True, exist_ok=True)
        self.json = {}
        self.bin = {}

    def _name(self, session: int) -> str:
        return f"{session:08x}"

    def raw(self, session: int, data: bytes) -> None:
        handle = self.bin.get(session)
        if handle is None:
            handle = self.bin[session] = (self.dir / (self._name(session) + ".bin")).open("ab")
        handle.write(struct.pack("<H", len(data)) + data)
        handle.flush()

    def emit(self, obj: dict) -> None:
        session = obj.get("session")
        key = session if session is not None else 0
        handle = self.json.get(key)
        if handle is None:
            name = self._name(session) if session is not None else "unsessioned"
            handle = self.json[key] = (self.dir / (name + ".jsonl")).open("a")
        handle.write(json.dumps(obj, separators=(",", ":")) + "\n")
        handle.flush()

    def close(self) -> None:
        for handle in (*self.json.values(), *self.bin.values()):
            handle.close()


MEMORY_NAMES.update(_memory_names())


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--bind", default="0.0.0.0")
    parser.add_argument("--port", type=int, default=18195)
    parser.add_argument("--out", type=Path, default=ROOT / "build/telemetry")
    parser.add_argument("--file", type=Path, help="decode a saved length-prefixed stream instead of listening")
    args = parser.parse_args()
    files = SessionFiles(args.out)
    summary = {"frames": 0, "worst": 0.0, "gaps": 0}

    def emit(obj):
        files.emit(obj)
        if obj.get("type") == "frame":
            summary["frames"] += 1
            summary["worst"] = max(summary["worst"], obj.get("period_ms", 0.0))
        elif obj.get("note") in ("gap", "session", "summary", "undecodable"):
            print(json.dumps(obj), flush=True)

    receiver = Receiver(emit, files.raw)
    try:
        if args.file:
            for datagram in read_stream(args.file):
                receiver.feed(datagram)
            receiver.close()
            return 0
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        sock.bind((args.bind, args.port))
        sock.settimeout(1.0)
        print(f"ps2-telemetry: listening on {args.bind}:{args.port}, writing {files.dir}", flush=True)
        last = time.monotonic()
        while True:
            try:
                data, _peer = sock.recvfrom(65535)
                receiver.feed(data, time.time())
            except socket.timeout:
                pass
            now = time.monotonic()
            if now - last >= 1.0:
                state = receiver.current
                if state is not None:
                    print(f"session={state.session:08x} records/s frames={summary['frames']} "
                          f"worst_ms={summary['worst']:.1f} gaps={state.gaps} ring_dropped={state.ring_dropped} "
                          f"late={state.late} dup={state.duplicates}", flush=True)
                summary.update(frames=0, worst=0.0)
                last = now
    except KeyboardInterrupt:
        receiver.close()
        return 0
    finally:
        files.close()


if __name__ == "__main__":
    sys.exit(main())
