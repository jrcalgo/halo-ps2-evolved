#!/usr/bin/env python3
"""Sample rendered game frames through PINE while turning in PCSX2.

This samples the production s_c3r.frames counter. The reported FPS is wall-clock
FPS and is valid as guest FPS only when PCSX2's speed overlay stays at 100%.
"""
import argparse
import ctypes
import json
import os
import re
import statistics
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from collect_native_fixture import Pine

NM = ROOT / 'build/toolchain/install/ee/bin/mips64r5900el-ps2-elf-nm'


def frame_address(elf):
    out = subprocess.check_output([str(NM), '-S', str(elf)], text=True)
    rows = [line.split() for line in out.splitlines() if line.endswith(' s_c3r')]
    if len(rows) != 1 or int(rows[0][1], 16) < 12:
        raise ValueError('expected a single s_c3r object with active, gs_ready, frames prefix')
    return int(rows[0][0], 16) + 8


def x11_turn(display_name, key):
    x = ctypes.CDLL('libX11.so.6')
    t = ctypes.CDLL('libXtst.so.6')
    x.XOpenDisplay.argtypes = [ctypes.c_char_p]
    x.XOpenDisplay.restype = ctypes.c_void_p
    x.XStringToKeysym.argtypes = [ctypes.c_char_p]
    x.XStringToKeysym.restype = ctypes.c_ulong
    x.XKeysymToKeycode.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
    x.XKeysymToKeycode.restype = ctypes.c_uint
    x.XSetInputFocus.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_ulong]
    t.XTestFakeKeyEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_int, ctypes.c_ulong]
    x.XFlush.argtypes = [ctypes.c_void_p]
    display = x.XOpenDisplay(display_name.encode())
    if not display:
        raise RuntimeError('X display unavailable')
    tree = subprocess.check_output(['xwininfo', '-root', '-tree'], env={**os.environ, 'DISPLAY': display_name}, text=True)
    windows = re.findall(r'(0x[0-9a-f]+).*?HPS2-', tree, re.I)
    if not windows:
        raise RuntimeError('PCSX2 window unavailable')
    x.XSetInputFocus(display, int(windows[-1], 16), 1, 0)
    code = x.XKeysymToKeycode(display, x.XStringToKeysym(key.encode()))
    if not code:
        raise RuntimeError(f'unknown X key {key}')
    def press(down):
        t.XTestFakeKeyEvent(display, code, int(down), 0)
        x.XFlush(display)
    return press


def capture(display, path):
    xwd = path.with_suffix('.xwd')
    subprocess.run(['xwd', '-root', '-silent', '-out', str(xwd)], env={**os.environ, 'DISPLAY': display}, check=True)
    subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-f', 'xwd_pipe', '-i', str(xwd), '-frames:v', '1', str(path)], check=True)
    xwd.unlink()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--elf', type=Path, required=True)
    p.add_argument('--socket', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--display', default=':209')
    p.add_argument('--key', default='H')
    p.add_argument('--seconds', type=float, default=16)
    p.add_argument('--interval', type=float, default=.01)
    a = p.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    pine = Pine(a.socket)
    addr = frame_address(a.elf)
    press = x11_turn(a.display, a.key)
    samples = []
    try:
        # Sample FPS in the first turn. Keep screenshot calls out of this interval.
        start = time.monotonic()
        press(True)
        while time.monotonic() - start < a.seconds:
            now = time.monotonic()
            frame = int.from_bytes(pine.read(addr, 4), 'little')
            samples.append((now, frame))
            time.sleep(a.interval)
        press(False)
        time.sleep(.5)
        # Repeat the same turn and capture four distinct headings.
        capture(a.display, a.out / 'heading-0.png')
        press(True)
        for index in range(1, 5):
            time.sleep(a.seconds / 4)
            capture(a.display, a.out / f'heading-{index}.png')
        press(False)
    finally:
        press(False)
        pine.close()
    changes = [(t, f) for t, f in samples if not samples or f >= samples[0][1]]
    observed = [(t, f) for i, (t, f) in enumerate(changes) if i == 0 or f != changes[i - 1][1]]
    gaps = [1000 * (observed[i][0] - observed[i - 1][0]) for i in range(1, len(observed)) if observed[i][1] - observed[i - 1][1] == 1]
    span = samples[-1][0] - samples[0][0]
    frames = samples[-1][1] - samples[0][1]
    result = {'frame_address': hex(addr), 'seconds': span, 'frames': frames,
              'wall_fps': frames / span, 'samples': len(samples), 'unique_frames': len(observed),
              'skipped_counter_values': sum(max(0, observed[i][1] - observed[i - 1][1] - 1) for i in range(1, len(observed))),
              'observed_gap_ms_p50': statistics.median(gaps) if gaps else None,
              'observed_gap_ms_max': max(gaps) if gaps else None,
              'observed_gaps_over_33_3': sum(g > 33.3 for g in gaps),
              'note': 'Wall FPS depends on PCSX2 speed; observed gaps are quantized by PINE polling.'}
    (a.out / 'samples.jsonl').write_text(''.join(json.dumps({'monotonic': t, 'frame': f}) + '\n' for t, f in samples))
    (a.out / 'summary.json').write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
