"""Radar RGB and alpha are preserved independently, not world-quantized."""
import ctypes
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from hcu_profile_bitmap import (BitmapProfileError, RADAR_BITMAP_IMAGES,
    _convert_radar_rgba, _convert_radar_texture, _engine_tex_reader)
from halo2ps2 import bitmaps, texconv


def assert_exact(texture, rgba):
    payload = texconv.build_texs([texture], [])
    section = texconv.parse_texs(payload)
    record = section.textures[0]
    count = texture.width * texture.height
    assert record["psm"] == texconv.PSMT8 and record["mips"] == 1
    palette = texconv.parse_clut(texture.clut, 256)
    indices = section.mip(record, 0)[2][:count]
    actual = [palette[index] for index in indices]
    expected = [tuple(rgba[i:i + 3]) + (texconv.ps2_alpha(rgba[i + 3]),)
                for i in range(0, len(rgba), 4)]
    assert actual == expected
    assert _engine_tex_reader()(ctypes.create_string_buffer(payload), len(payload))


def test_exact_palette_preserves_low_rgb_bits_and_hidden_rgb():
    colors = [(3, 5, 7, 0), (4, 6, 8, 1), (5, 7, 9, 127), (6, 8, 10, 255)]
    rgba = bytes(channel for color in colors * 16 for channel in color)
    texture = _convert_radar_rgba(123, rgba, 8, 8)
    assert_exact(texture, rgba)
    assert texture.rms == 0.0
    assert texture.mips == _convert_radar_rgba(123, rgba, 8, 8).mips


def test_exact_palette_refuses_unrepresentable_radar():
    rgba = bytes(channel for i in range(512)
                 for channel in (i & 255, i >> 8, 1, 255))
    with pytest.raises(BitmapProfileError, match="palette capacity"):
        _convert_radar_rgba(123, rgba, 32, 16)


def test_retail_radar_images_preserve_every_texel():
    path = ROOT / "build/retail-maps/decompressed/bloodgulch.map"
    if not path.is_file():
        pytest.skip("retail Blood Gulch source unavailable")
    source = texconv.MapData.open(path)
    seen = set()
    for entry in source.index.entries:
        wanted = RADAR_BITMAP_IMAGES.get(entry.path.casefold(), ())
        if entry.group != "bitm" or not wanted:
            continue
        for image in source.images(entry.tag_id):
            if image.index not in wanted:
                continue
            seen.add((entry.path.casefold(), image.index))
            width, height, rgba = bitmaps.decode_level(image, source.pixels(image), 0)
            sweep_border = entry.path.casefold() == r"ui\hud\bitmaps\hud_sweeper"
            texture = _convert_radar_texture(source, image, entry.tag_id, sweep_border=sweep_border)
            if sweep_border:
                assert (texture.width, texture.height) == (128, 128)
                assert texture.flags & texconv.TF_RADAR_SWEEP_PADDED
                padded = bytearray(bytes((0, 0, 0, 70)) * (128 * 128))
                for y in range(height):
                    start = ((32 + y) * 128 + 32) * 4
                    padded[start:start + width * 4] = rgba[y * width * 4:(y + 1) * width * 4]
                assert_exact(texture, bytes(padded))
                palette = texconv.parse_clut(texture.clut, 256)
                assert palette[texture.mips[0][0]] == (0, 0, 0, 35)
            else:
                assert (texture.width, texture.height) == (width, height)
                assert not texture.flags & texconv.TF_RADAR_SWEEP_PADDED
                assert_exact(texture, rgba)
    assert seen == {(path, index) for path, indices in RADAR_BITMAP_IMAGES.items()
                    for index in indices}
