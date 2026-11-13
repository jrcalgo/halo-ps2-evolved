"""World object snapshots are validated and committed as complete frames."""
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def test_world_snapshot(tmp_path):
    binary = tmp_path / "hcu-link-world"
    build = subprocess.run(
        ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Isrc",
         "tests/hcu_link_world_main.c", "src/stream/hcu_link.c", "-lm", "-o", str(binary)],
        cwd=ROOT, capture_output=True, text=True)
    assert build.returncode == 0, build.stdout + build.stderr
    run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True)
    assert run.returncode == 0, run.stdout + run.stderr
    assert "link-world-ok" in run.stdout
