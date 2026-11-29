import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ENGINE = ROOT / "submodules/halo-ps2/engine"


def test_camo_texel_offset_and_iso_tint(tmp_path):
    exe = tmp_path / "hcu_camo_shade_test"
    subprocess.run([
        "cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
        "-I", str(ENGINE / "src"),
        str(ROOT / "tests/hcu_camo_shade_main.c"),
        "-lm", "-o", str(exe),
    ], check=True, capture_output=True, text=True)
    subprocess.run([str(exe)], check=True, capture_output=True, text=True)
