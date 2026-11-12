"""Host test for the system link server list model (rows, blocked games, the joined game, leaving the pregame)."""
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def test_online_menu_rows(tmp_path):
    binary = tmp_path / "hcu-online-menu"
    build = subprocess.run(
        ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-array-parameter", "-Isrc",
         "-Isubmodules/halo-ce-universal/source", "tests/hcu_online_menu_main.c", "src/stream/hcu_online_menu.c",
         "src/stream/hcu_link.c", "src/stream/hcu_link_net.c", "-o", str(binary)],
        cwd=ROOT, capture_output=True, text=True)
    assert build.returncode == 0, build.stdout + build.stderr
    run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True)
    assert run.returncode == 0, run.stdout + run.stderr
    assert "online-menu-ok" in run.stdout
