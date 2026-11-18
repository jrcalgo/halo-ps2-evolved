"""Remote players drawn between the companion's places: smooth under jitter, carried one tick then held, teleports."""
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def test_online_interp(tmp_path):
    binary = tmp_path / "hcu-online-interp"
    build = subprocess.run(
        ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Isrc",
         "tests/hcu_online_interp_main.c", "src/stream/hcu_online_interp.c", "-lm", "-o", str(binary)],
        cwd=ROOT, capture_output=True, text=True)
    assert build.returncode == 0, build.stdout + build.stderr
    run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True)
    assert run.returncode == 0, run.stdout + run.stderr
    assert "online-interp-ok" in run.stdout
