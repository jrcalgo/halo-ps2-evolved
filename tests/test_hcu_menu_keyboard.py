"""Host test for the on-screen name keyboard used by the profile and game type name screens."""
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def test_menu_keyboard(tmp_path):
    binary = tmp_path / "hcu-menu-keyboard"
    build = subprocess.run(
        ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Isrc", "tests/hcu_menu_keyboard_main.c",
         "src/stream/hcu_menu_keyboard.c", "-o", str(binary)],
        cwd=ROOT, capture_output=True, text=True)
    assert build.returncode == 0, build.stdout + build.stderr
    run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True)
    assert run.returncode == 0, run.stdout + run.stderr
    assert "menu-keyboard-ok" in run.stdout
