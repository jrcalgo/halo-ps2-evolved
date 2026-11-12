"""Host test for the retail front-end package reader and VRAM planner (needs the retail ui.map or XISO)."""
import os
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))


def _package(tmp_path_factory) -> Path:
    candidates = [
        Path(os.environ.get("HALO_UI_MAP", "")) if os.environ.get("HALO_UI_MAP") else None,
        ROOT / "build/retail-maps/decompressed/ui.map",
    ]
    xiso = Path(os.environ.get("HALO_RETAIL_XISO", Path.home() / "Documents/Halo/Halo - Combat Evolved.xiso.iso"))
    out = tmp_path_factory.mktemp("frontend") / "menu_frontend.bin"
    for ui_map in candidates:
        if ui_map is not None and ui_map.is_file():
            cmd = [sys.executable, "-I", str(ROOT / "tools/hcu_frontend_layout.py"), "--ui-map", str(ui_map), "--out", str(out)]
            break
    else:
        if not xiso.is_file():
            pytest.skip("no retail ui.map or XISO")
        cmd = [sys.executable, "-I", str(ROOT / "tools/hcu_frontend_layout.py"), str(xiso), "--out", str(out)]
    done = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True)
    assert done.returncode == 0, done.stdout + done.stderr
    return out


def test_menu_ui_reader_and_planner(tmp_path_factory, tmp_path):
    package = _package(tmp_path_factory)
    binary = tmp_path / "hcu-menu-ui"
    build = subprocess.run(
        ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Isrc", "tests/hcu_menu_ui_main.c",
         "src/stream/hcu_menu_ui.c", "-o", str(binary)],
        cwd=ROOT, capture_output=True, text=True)
    assert build.returncode == 0, build.stdout + build.stderr
    run = subprocess.run([str(binary), str(package)], cwd=ROOT, capture_output=True, text=True)
    assert run.returncode == 0, run.stdout + run.stderr
    assert "menu-ui-ok" in run.stdout
