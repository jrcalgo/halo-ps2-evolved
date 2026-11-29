"""Exercise complete radar capture with the actual CE queue implementation."""
from pathlib import Path
import shutil
import signal
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]
HCU = ROOT / "submodules/halo-ce-universal"


def test_radar_capture_is_atomic(tmp_path):
    compiler = shutil.which("gcc-13") or shutil.which("gcc")
    if not compiler:
        pytest.skip("GCC unavailable for CE ILP32 capture")
    includes = ["source", "source/cseries", "source/math", "source/render", "source/tag_files",
                "source/bitmaps", "source/rasterizer", "source/rasterizer/common", "port/ps2/include",
                "port/linux/game", "port/include", "port/include/xdk"]
    exe = tmp_path / "radar-capture"
    cmd = [compiler, "-m32", "-std=gnu99", "-fms-extensions", "-fshort-wchar", "-fwrapv",
           "-fno-strict-aliasing", "-w", "-ffunction-sections", "-fdata-sections",
           "-include", str(ROOT / "tests/soundreq_host_prefix.h")]
    for directory in includes:
        cmd.extend(["-I", str(HCU / directory)])
    cmd.extend(["-Wl,--gc-sections", "-o", str(exe), str(ROOT / "tests/hcu_motion_capture_main.c"),
                str(HCU / "port/ps2/src/ps2_bitmap_requests.c")])
    built = subprocess.run(cmd, capture_output=True, text=True)
    if built.returncode and ("bits/libc-header-start.h" in built.stderr or "cannot find -lc" in built.stderr):
        pytest.skip("32-bit C development files unavailable")
    assert built.returncode == 0, built.stderr
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    if run.returncode == -signal.SIGSYS:
        pytest.skip("sandbox blocks native ILP32 execution")
    assert run.returncode == 0, f"exit={run.returncode}: {run.stdout}{run.stderr}"
