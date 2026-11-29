"""Actual dispatcher packets preserve retail radar accumulation and fence ownership."""
from pathlib import Path
import shutil
import struct
import subprocess
import sys

import pytest

ROOT = Path(__file__).resolve().parents[1]
ENGINE = ROOT / "submodules/halo-ps2/engine"
HCU = ROOT / "submodules/halo-ce-universal"
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "submodules/halo-ps2/tools")]


def _package(path):
    from halo2ps2 import texconv
    from hcu_profile_chunks import encode
    sweep = texconv.convert_rgba(1, bytes((0, 0, 0, 70)) * (128 * 128),
                                128, 128, texconv.CLASS_BLEND, force_bits=8, max_levels=1)
    sweep.flags |= 0x40
    mask = texconv.convert_rgba(2, bytes((255, 255, 255, 128)) * (64 * 64),
                               64, 64, texconv.CLASS_BLEND, force_bits=8, max_levels=1)
    path.write_bytes(encode(1, {(1, 0): b"ce", (3, 0): b"sound",
                              (2, 1): texconv.build_texs([sweep], []),
                              (2, 2): texconv.build_texs([mask], [])}))


def _registers(packet):
    """Walk DMA CNT, VIF DIRECT and packed GIF records independently."""
    at = 0
    out = []
    while at < len(packet):
        dma, = struct.unpack_from("<Q", packet, at)
        assert dma >> 28 & 7 == 1
        count = dma & 65535
        end = at + 16 + count * 16
        vif = struct.unpack_from("<4I", packet, at + 16)
        assert vif[3] >> 24 == 0x50 and vif[3] & 65535 == count - 1
        pos = at + 32
        while pos < end:
            tag, regs = struct.unpack_from("<2Q", packet, pos)
            loops, nregs = tag & 32767, tag >> 60 or 16
            pos += 16
            assert tag >> 58 & 3 == 0
            for _ in range(loops):
                for r in range(nregs):
                    data, address = struct.unpack_from("<2Q", packet, pos)
                    if (regs >> (r * 4)) & 15 == 14:
                        out.append((address, data))
                    elif (regs >> (r * 4)) & 15 == 3:
                        # Every sampled UV is nonnegative and within the
                        # physical padded128 (or mask64) image.
                        assert data & 0x3FFF <= 128 * 16
                        assert data >> 32 & 0x3FFF <= 128 * 16
                    pos += 16
        assert pos == end
        at = end
    assert at == len(packet)
    return out


def test_radar_groups_are_isolated_atomic_and_fenced(tmp_path):
    cc = shutil.which("cc")
    if not cc:
        pytest.skip("C compiler unavailable")
    sources = [ROOT / "tests/hcu_radar_composite_main.c",
               ROOT / "src/stream/hcu_bitmap_dispatch.c", ROOT / "src/stream/hcu_bitmap_quad.c",
               ROOT / "src/stream/hcu_asset_profile.c", ROOT / "src/stream/sha256.c",
               *(ENGINE / f"src/render/{p}.c" for p in ("chain", "texcache", "upload", "hud_effect")),
               ENGINE / "src/world/tex.c"]
    exe = tmp_path / "radar"
    command = [cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-ffunction-sections", "-fdata-sections",
               "-I", str(ROOT / "src"), "-I", str(ENGINE / "src"),
               "-I", str(HCU / "port/ps2/include"), *(str(p) for p in sources),
               "-Wl,--gc-sections", "-lm", "-o", str(exe)]
    built = subprocess.run(command, text=True, capture_output=True)
    assert built.returncode == 0, built.stderr
    package = tmp_path / "radar.hcp"
    _package(package)
    packets = []
    for mode in range(8):
        target = tmp_path / f"mode{mode}.bin"
        ran = subprocess.run([str(exe), str(package), str(mode), str(target)], capture_output=True, text=True)
        assert ran.returncode == 0, f"mode{mode}: rc={ran.returncode} {ran.stdout} {ran.stderr}"
        packets.append(target.read_bytes())
    for mode in (1, 2, 3, 5):
        assert packets[mode] == b""
    for mode, groups in ((0, 1), (4, 2), (6, 1), (7, 1)):
        regs = _registers(packets[mode])
        frames = [v for a, v in regs if a == 0x4C]
        # Clear RGBA, write RGB scratch only, then restore parent; no mask
        # multiplication can affect the parent's draw buffer.
        assert len(frames) == groups * 4
        for n in range(groups):
            clear, scratch, restored, final = frames[n * 4:n * 4 + 4]
            assert clear & 0x1FF == 32 + n * 2
            assert clear >> 16 & 63 == 1 and clear >> 24 & 63 == 0
            assert scratch == clear | (0xFF000000 << 32)
            assert restored == final == (10 << 16) | (0xA << 24)
        alphas = [v for a, v in regs if a == 0x42]
        # Sweep Cd*As followed by raw Cs addition, then mask Cd*As;
        # final sampled target adds to the previously restored framebuffer.
        assert alphas.count(0x89) == groups * 10
        assert alphas.count((128 << 32) | 0x68) == groups * 10
        assert any(a == 0x3F for a, _ in regs)  # TEXFLUSH before render-target sampling.
