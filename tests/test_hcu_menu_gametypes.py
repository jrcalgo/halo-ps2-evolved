"""Host tests of the EDIT GAMETYPES model: the retail flow, and every option row's value count against the retail
front-end package (needs the retail ui.map or XISO for the second test)."""
import os
import re
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

SOURCES = [
    "tests/hcu_menu_gametypes_main.c",
    "src/stream/hcu_menu_gametypes.c",
    "src/stream/hcu_main_menu.c",
    "src/stream/hcu_menu_settings.c",
    "src/stream/hcu_menu_keyboard.c",
    "src/stream/hcu_online_menu.c",
    "src/stream/hcu_link.c",
    "src/stream/hcu_link_net.c",
]


@pytest.fixture(scope="module")
def binary(tmp_path_factory):
    path = tmp_path_factory.mktemp("gametypes") / "hcu-menu-gametypes"
    build = subprocess.run(
        ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-array-parameter", "-Isrc",
         "-Isubmodules/halo-ce-universal/source", *SOURCES, "-o", str(path)],
        cwd=ROOT, capture_output=True, text=True)
    assert build.returncode == 0, build.stdout + build.stderr
    return path


def test_gametype_flow(binary):
    run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True)
    assert run.returncode == 0, run.stdout + run.stderr
    assert "gametypes-ok" in run.stdout


def _package(tmp_path_factory) -> Path:
    candidates = [
        Path(os.environ["HALO_UI_MAP"]) if os.environ.get("HALO_UI_MAP") else None,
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


def test_option_rows_match_retail_package(binary, tmp_path_factory):
    import hcu_frontend_layout as layout

    package = layout.Package(_package(tmp_path_factory).read_bytes())
    table = subprocess.run([str(binary), "table"], cwd=ROOT, capture_output=True, text=True)
    assert table.returncode == 0, table.stdout + table.stderr
    kinds, rows = {}, {}
    for line in table.stdout.splitlines():
        m = re.match(r"kind (\d+) screen (\d+) rows (\d+) help (\d+)", line)
        if m:
            kinds[int(m.group(1))] = tuple(int(g) for g in m.groups()[1:])
            continue
        m = re.match(r"row (\d+) (\d+) (\d+)", line)
        if m:
            rows[(int(m.group(1)), int(m.group(2)))] = int(m.group(3))
    assert len(kinds) == 8
    for kind, (screen_id, row_count, help_total) in kinds.items():
        screen = package.screens[screen_id]
        ops = package.screen_ops(screen)
        # a spinner's value text op: item >= 0, centre justified, with a string list
        spinners = {}
        for op in ops:
            if op["kind"] == 1 and op["item"] >= 0 and op["just"] == 2 and op["a"] != 0xFFFF:
                spinners[op["item"]] = package.lists[op["a"]]["strings"]
        helps = [package.lists[op["a"]]["strings"] for op in ops
                 if op["kind"] == 1 and op["item"] < 0 and op["a"] != 0xFFFF and package.lists[op["a"]]["name"].startswith("cap_")]
        where = f"{screen['name']} ({kind})"
        assert sorted(spinners) == list(range(row_count)), where
        for row in range(row_count):
            assert len(spinners[row]) == rows[(kind, row)], f"{where} row {row}: {spinners[row]}"
        assert len(helps) == 1 and len(helps[0]) == help_total, where
