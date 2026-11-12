"""The retail front-end package (tools/hcu_frontend_layout.py, docs/menu-frontend-package.md).

The retail checks build the package from the user's own Halo CE Xbox XISO ($HALO_RETAIL_XISO, default
~/Documents/Halo/Halo - Combat Evolved.xiso.iso, or a decompressed ui.map in $HALO_UI_MAP / build/retail-maps) and skip
when it is absent; no retail bytes are committed."""
import os
import struct
import sys
import tempfile
from pathlib import Path

import numpy as np
import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

import hcu_frontend_layout as layout  # noqa: E402

DEFAULT_XISO = Path.home() / "Documents/Halo/Halo - Combat Evolved.xiso.iso"


def _ui_map_source():
    explicit = os.environ.get("HALO_UI_MAP")
    if explicit and Path(explicit).is_file():
        return Path(explicit), None
    cached = ROOT / "build/retail-maps/decompressed/ui.map"
    if cached.is_file():
        return cached, None
    iso = Path(os.environ.get("HALO_RETAIL_XISO", DEFAULT_XISO)).expanduser()
    return None, iso if iso.is_file() else None


@pytest.fixture(scope="module")
def package():
    ui_map, iso = _ui_map_source()
    if ui_map is None and iso is None:
        pytest.skip("retail XISO / ui.map not available")
    with tempfile.TemporaryDirectory(prefix="hcu-frontend-test-") as folder:
        if ui_map is None:
            ui_map = layout.extract_ui_map(iso, Path(folder))
        data = layout.build_package(ui_map, log=lambda *_: None)
    return layout.Package(data)


# -- no retail data needed -------------------------------------------------------------------------------------------
def test_screen_table_is_unique_and_header_matches():
    names = [name for name, _path in layout.SCREENS]
    assert len(names) == len(set(names))
    assert names[0] == "TITLE"
    assert (ROOT / "src/stream/hcu_menu_screens.h").read_text() == layout.screens_header()


def test_gradient_keys_keep_hairlines_and_ramps():
    column = np.zeros((100, 4))
    column[20:80] = np.linspace((0, 0, 0, 100), (60, 60, 60, 200), 60)[:, :]
    column[10] = (50, 150, 250, 255)
    keys = layout.gradient_keys(column)
    assert keys[0][0] == 0 and keys[-1][0] == 100
    assert len(keys) <= layout.GRADIENT_MAX_KEYS and all(a[0] <= b[0] for a, b in zip(keys, keys[1:]))
    assert (10, (50, 150, 250, 255)) in keys and (11, (50, 150, 250, 255)) in keys      # the 1 pixel line is its own segment


def test_quantize_frame_keeps_soft_alpha_in_the_palette():
    from PIL import Image
    pixels = np.zeros((16, 16, 4), dtype=np.uint8)
    pixels[:, :, :3] = (40, 150, 255)
    pixels[:, :, 3] = np.linspace(40, 200, 16).astype(np.uint8)[None, :]
    indices, clut, empty = layout.quantize_frame(Image.fromarray(pixels))
    assert len(indices) == 256 and len(clut) == 1024
    alphas = {clut[((i & 0xE7) | ((i & 0x08) << 1) | ((i & 0x10) >> 1)) * 4 + 3] for i in set(indices)}
    assert len(alphas) > 4 and max(alphas) <= 0x80


# -- retail package --------------------------------------------------------------------------------------------------
def test_header_and_tables(package):
    data = package.data
    assert data[:4] == b"HFE1" and package.version == 1
    assert package.total == len(data)
    assert package.n_screens == len(layout.SCREENS) and package.n_fonts >= 2
    offsets = [package.off_bitmaps, package.off_frames, package.off_fonts, package.off_lists, package.off_screens,
               package.off_ops, package.off_names, package.off_blob]
    assert offsets[0] == 128
    assert offsets == sorted(offsets) and package.off_blob % 16 == 0 and package.off_blob <= package.total
    sizes = [layout.BITMAP_SIZE * package.n_bitmaps, layout.FRAME_SIZE * package.n_frames,
             layout.FONT_SIZE * package.n_fonts, layout.LIST_SIZE * package.n_lists,
             layout.SCREEN_SIZE * package.n_screens, layout.OP_SIZE * package.n_ops]
    for start, end, size in zip(offsets, offsets[1:], sizes):
        assert end - start == size
    assert (layout.BITMAP_SIZE, layout.FRAME_SIZE, layout.FONT_SIZE, layout.LIST_SIZE, layout.SCREEN_SIZE,
            layout.OP_SIZE) == (8, 32, 32, 8, 24, 28)
    assert struct.calcsize("<BBhhhhhHHHHIBBBB") == layout.OP_SIZE
    assert struct.calcsize("<HHHHIIHHHHHHHH") == layout.FRAME_SIZE
    assert [s["name"] for s in package.screens] == [name for name, _path in layout.SCREENS]
    assert [s["id"] for s in package.screens] == list(range(package.n_screens))


def test_blob_references_are_inside_the_package(package):
    blob = package.total - package.off_blob
    for frame in package.frames:
        if frame["flags"] & layout.FRAME_SOLID:
            assert frame["clut_off"] + 4 <= blob and frame["pages"] == 0
        elif frame["flags"] & layout.FRAME_GRADIENT:
            count = struct.unpack_from("<H", package.data, package.off_blob + frame["pix_off"])[0]
            assert 2 <= count <= layout.GRADIENT_MAX_KEYS and frame["pix_off"] + 4 + 8 * count <= blob
        else:
            assert frame["sw"] >= 128 and frame["sw"] & (frame["sw"] - 1) == 0 and frame["sh"] % 8 == 0
            assert frame["pix_off"] + frame["sw"] * frame["sh"] <= blob and frame["clut_off"] + 1024 <= blob
            assert frame["pages"] == frame["sw"] // 128 * -(-frame["sh"] // 64)
            assert frame["tw"] <= frame["sw"] and frame["th"] <= frame["sh"]
            assert frame["cx"] + frame["cw"] <= frame["w"] and frame["cy"] + frame["ch"] <= frame["h"]
    for font in package.fonts:
        assert font["atlas_off"] + font["atlas_w"] * font["atlas_h"] <= blob
        assert font["glyph_off"] + 16 * font["glyph_count"] <= blob
        assert font["atlas_w"] >= 128 and font["atlas_h"] & (font["atlas_h"] - 1) == 0
        for code, (_adv, x, y, w, h, _ox, _oy) in font["glyphs"].items():
            assert 32 <= code <= 126 and x + w <= font["atlas_w"] and y + h <= font["atlas_h"]
    assert [bitmap["frame_count"] for bitmap in package.bitmaps]
    for bitmap in package.bitmaps:
        assert bitmap["first_frame"] + bitmap["frame_count"] <= package.n_frames and bitmap["name"] < package.n_names
    for screen_list in package.lists:
        assert screen_list["strings"] is not None
    assert package.n_lists == 122


def test_every_op_reference_is_in_range(package):
    for screen in package.screens:
        assert screen["first_op"] + screen["op_count"] <= package.n_ops
        assert all(0 <= i < package.n_frames for i in screen["set"])
        for op in package.screen_ops(screen):
            assert op["tag"] < package.n_names and op["kind"] in (0, 1, 2)
            assert 0 <= op["x0"] <= op["x1"] and op["y0"] <= op["y1"] and op["item"] >= -1
            if op["kind"] in (layout.OP_BITMAP, layout.OP_SOLID):
                bitmap = package.bitmaps[op["a"]]
                assert op["b"] < bitmap["frame_count"] and op["font"] == 0xFFFF
                first = bitmap["first_frame"]
                # the screen keeps the frame it shows when idle resident, and the focus frame for list items
                assert first + op["b"] in screen["set"]
                if op["flags"] & layout.OPF_FOCUS_FRAME and bitmap["frame_count"] > 1:
                    assert first + 1 in screen["set"] or bitmap["flags"] & layout.BITMAP_STREAMED
            else:
                assert op["font"] < package.n_fonts
                assert op["a"] == layout.NO_STRING or op["a"] < package.n_lists
                if op["a"] != layout.NO_STRING and op["b"] != layout.NO_STRING:
                    assert op["b"] < len(package.lists[op["a"]]["strings"])


def test_screen_page_budgets(package):
    for screen in package.screens:
        assert package.screen_pages(screen) <= layout.PAGE_BUDGET, screen["name"]
    streamed = [b for b in package.bitmaps if b["flags"] & layout.BITMAP_STREAMED]
    assert streamed                                         # the many-frame colour / controller pictures
    for bitmap in streamed:
        assert max(package.frames[bitmap["first_frame"] + i]["pages"] for i in range(bitmap["frame_count"])) <= 16


def test_title_screen_items(package):
    screen = package.screen("TITLE")
    texts = {}
    for op in package.screen_ops(screen):
        if op["kind"] == layout.OP_TEXT and op["item"] >= 0:
            texts[op["item"]] = package.string(op["a"], op["b"])
    assert [texts[i] for i in range(4)] == ["LOAD CAMPAIGN", "MULTIPLAYER", "SETTINGS", "GAME DEMOS"]
    focus_frames = [op for op in package.screen_ops(screen) if op["kind"] == layout.OP_BITMAP and op["flags"] & 1]
    assert len(focus_frames) == 4
    # the retail labels are baked into the art: their text is invisible (alpha 0)
    assert all(op["argb"] >> 24 == 0 for op in package.screen_ops(screen) if op["kind"] == layout.OP_TEXT and op["item"] >= 0)


def test_multiplayer_type_screen_text(package):
    strings = [package.string(op["a"], op["b"]) for op in package.screen_ops(package.screen("MP_TYPE"))
               if op["kind"] == layout.OP_TEXT and op["a"] != layout.NO_STRING and op["b"] != layout.NO_STRING]
    assert "EDIT GAMETYPES" in strings and "SPLIT SCREEN" in strings
    # the full-screen gradient is a gradient frame, the divider line a solid rect
    ops = package.screen_ops(package.screen("MP_TYPE"))
    assert any(op["kind"] == layout.OP_SOLID for op in ops)
    first = package.bitmaps[ops[0]["a"]]
    assert package.frames[first["first_frame"]]["flags"] & layout.FRAME_GRADIENT


def test_advanced_controls_has_five_option_rows(package):
    ops = package.screen_ops(package.screen("ADVANCED_CONTROLS"))
    rows = {op["item"] for op in ops if op["item"] >= 0}
    assert rows == {0, 1, 2, 3, 4}
    row_backgrounds = [op for op in ops if op["kind"] == layout.OP_BITMAP and op["flags"] & layout.OPF_FOCUS_FRAME]
    assert len(row_backgrounds) == 5
    # a row's label and its spinner value belong to the row but only the row's own bitmap shows focus
    assert all(op["flags"] & layout.OPF_FOCUS_WHITE == 0 for op in ops if op["kind"] == layout.OP_TEXT)
    labels = [package.string(op["a"], op["b"]) for op in ops if op["kind"] == layout.OP_TEXT and op["item"] == 0]
    assert any("INVERT THUMBSTICK" in label for label in labels)
    arrows = [op for op in ops if op["flags"] & (layout.OPF_LIST_HEADER | layout.OPF_LIST_FOOTER)]
    assert len(arrows) == 10                                  # a header and a footer arrow per spinner


def test_string_lists_and_names(package):
    by_name = {}
    for entry in package.lists:
        by_name.setdefault(entry["name"], entry["strings"])
    assert by_name["main_menu_options"][1:5] == ["LOAD CAMPAIGN", "MULTIPLAYER", "SETTINGS", "GAME DEMOS"]
    assert {"multiplayer_options", "mp_map_list", "map_data", "button_key"} <= set(by_name)
    assert {package.names[font["name"]] for font in package.fonts} >= {"large_ui", "small_ui"}


def test_preview_renders_from_the_package(package):
    image = layout.render_screen(package, package.screen("MP_TYPE"))
    assert image.size == (640, 480)
    pixels = np.asarray(image.convert("RGB"))
    assert pixels.max() > 200 and pixels[:20].mean() < pixels[100:300].mean() + 30      # text and gradient drawn
    assert "TITLE" in layout.format_dump(package)
