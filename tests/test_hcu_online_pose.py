"""The remote biped palette must follow its relocated world root."""
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def test_remote_palette_relocation(tmp_path):
    binary = tmp_path / "hcu-online-pose"
    build = subprocess.run(
        ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Isrc",
         "-Isubmodules/halo-ce-universal/port/ps2/include",
         "tests/hcu_online_pose_main.c", "-o", str(binary)],
        cwd=ROOT, capture_output=True, text=True)
    assert build.returncode == 0, build.stdout + build.stderr
    run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True)
    assert run.returncode == 0, run.stdout + run.stderr
    assert "online-pose-ok" in run.stdout
