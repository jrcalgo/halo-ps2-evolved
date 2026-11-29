import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def test_motion_sweep_uv_matches_the_tick(tmp_path):
    exe = tmp_path / "hcu_motion_sweep_test"
    subprocess.run([
        "cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
        "-I", str(ROOT / "submodules/halo-ce-universal/source/interface"),
        str(ROOT / "tests/hcu_motion_sweep_main.c"),
        "-lm", "-o", str(exe),
    ], check=True, capture_output=True, text=True)
    subprocess.run([str(exe)], check=True, capture_output=True, text=True)
