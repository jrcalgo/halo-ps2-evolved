from pathlib import Path
import sys

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from build_hcu_opl_iso import (
    assert_diagnostic_elves_have_live_telemetry,
    assert_release_omits_live_telemetry,
)


def test_release_iso_rejects_live_telemetry(tmp_path):
    elf = tmp_path / "HPS2_000.01"
    elf.write_bytes(b"ELF HALO_PS2_OPL_DIAG_TELEMETRY ready")
    with pytest.raises(RuntimeError, match="OPL diagnostic ISO"):
        assert_release_omits_live_telemetry([elf])


def test_release_iso_accepts_a_play_elf(tmp_path):
    elf = tmp_path / "BLOODGUL.ELF"
    elf.write_bytes(b"ELF play")
    assert_release_omits_live_telemetry([elf])


def test_diagnostic_iso_requires_live_telemetry(tmp_path):
    elf = tmp_path / "HPS2_000.01"
    elf.write_bytes(b"ELF play")
    with pytest.raises(RuntimeError, match="requires live telemetry"):
        assert_diagnostic_elves_have_live_telemetry([elf])
    elf.write_bytes(b"ELF HALO_PS2_OPL_DIAG_TELEMETRY ms=0")
    assert_diagnostic_elves_have_live_telemetry([elf])


@pytest.mark.parametrize("content", [b"ELF HALO_PS2_TELEMETRY_V1", b"ELF .symtab hcu_telemetry_service"])
def test_release_iso_rejects_binary_telemetry(tmp_path, content):
    elf = tmp_path / "BLOODGUL.ELF"
    elf.write_bytes(content)
    with pytest.raises(RuntimeError, match="telemetry build"):
        assert_release_omits_live_telemetry([elf])


def test_telemetry_build_satisfies_the_live_telemetry_requirement(tmp_path):
    elf = tmp_path / "BLOODGUL.ELF"
    elf.write_bytes(b"ELF HALO_PS2_TELEMETRY_V1")
    assert_diagnostic_elves_have_live_telemetry([elf])


def test_iso_builder_refuses_stock_sdrdrv(tmp_path):
    import pytest
    import build_hcu_opl_iso as iso
    if not iso.STOCK_SDRDRV.is_file():
        pytest.skip("ps2sdk not built")
    stock = iso.STOCK_SDRDRV.read_bytes()
    bad = tmp_path / "menu.elf"
    bad.write_bytes(b"\x7fELF" + bytes(64) + stock + bytes(64))
    good = tmp_path / "ok.elf"
    changed = bytearray(stock)
    changed[len(changed) // 2] ^= 0xFF
    good.write_bytes(b"\x7fELF" + bytes(64) + bytes(changed) + bytes(64))
    assert iso.elf_carries_stock_sdrdrv(bad)
    assert not iso.elf_carries_stock_sdrdrv(good)
    with pytest.raises(SystemExit):
        iso.assert_no_stock_sdrdrv([good, bad])
    iso.assert_no_stock_sdrdrv([good])
