"""Companion self state is complete before it becomes visible to the game."""
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def test_companion_self_state(tmp_path):
    binary = tmp_path / "hcu-link-self"
    build = subprocess.run(
        ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Isrc",
         "tests/hcu_link_self_main.c", "src/stream/hcu_link.c", "-lm", "-o", str(binary)],
        cwd=ROOT, capture_output=True, text=True)
    assert build.returncode == 0, build.stdout + build.stderr
    run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True)
    assert run.returncode == 0, run.stdout + run.stderr
    assert "link-self-ok" in run.stdout
