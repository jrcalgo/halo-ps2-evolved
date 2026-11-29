#!/usr/bin/env python3
"""Hold Down on a private PCSX2 X display after the C3 tick loop begins."""
import argparse
import ctypes
import re
import subprocess
import time
from pathlib import Path


def window_id():
    tree = subprocess.check_output(["xwininfo", "-root", "-tree"], text=True)
    matches = re.findall(r'(0x[0-9a-f]+).*hcu-gameplay-machine', tree, re.I)
    return int(matches[-1], 16) if matches else None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--log", type=Path, required=True)
    parser.add_argument("--timeout", type=float, default=100)
    args = parser.parse_args()
    start = time.monotonic()
    while time.monotonic() - start < args.timeout:
        if args.log.exists() and "production-ce-ticks-begin" in args.log.read_text(errors="replace"):
            break
        time.sleep(.2)
    else:
        raise SystemExit("C3 tick loop did not begin")
    # Let the spawn-facing view settle before changing the first player's aim.
    time.sleep(5)
    window = window_id()
    if window is None:
        raise SystemExit("PCSX2 window not found")
    x11, xtest = ctypes.CDLL("libX11.so.6"), ctypes.CDLL("libXtst.so.6")
    x11.XOpenDisplay.restype = ctypes.c_void_p
    display = x11.XOpenDisplay(None)
    if not display:
        raise SystemExit("X display unavailable")
    x11.XStringToKeysym.argtypes = [ctypes.c_char_p]
    x11.XStringToKeysym.restype = ctypes.c_ulong
    x11.XKeysymToKeycode.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
    x11.XKeysymToKeycode.restype = ctypes.c_uint
    x11.XSetInputFocus.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_ulong]
    xtest.XTestFakeKeyEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_int, ctypes.c_ulong]
    key = x11.XKeysymToKeycode(display, x11.XStringToKeysym(b"Down"))
    x11.XSetInputFocus(display, window, 1, 0)
    xtest.XTestFakeKeyEvent(display, key, 1, 0)
    x11.XFlush(display)
    print(f"down_begin_ns={time.monotonic_ns()} window={window:#x}", flush=True)
    time.sleep(2)
    xtest.XTestFakeKeyEvent(display, key, 0, 0)
    x11.XFlush(display)
    print(f"down_end_ns={time.monotonic_ns()}", flush=True)
    x11.XCloseDisplay(display)


if __name__ == "__main__":
    main()
