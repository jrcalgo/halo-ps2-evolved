"""The Link player loadout is validated, taken once, and stale ones ignored."""
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def test_loadout_event(tmp_path):
    binary = tmp_path / "hcu-link-loadout"
    build = subprocess.run(
        ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Isrc",
         "tests/hcu_link_loadout_main.c", "src/stream/hcu_link.c", "-lm", "-o", str(binary)],
        cwd=ROOT, capture_output=True, text=True)
    assert build.returncode == 0, build.stdout + build.stderr
    run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True)
    assert run.returncode == 0, run.stdout + run.stderr
    assert "link-loadout-ok" in run.stdout
