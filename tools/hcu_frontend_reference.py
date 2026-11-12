#!/usr/bin/env python3
"""Render retail front-end screens from ``ui.map`` to 640x480 PNGs: the pixel reference the PS2 menu is checked against.

A screen is a tree of ``DeLa`` widgets (tools/hcu_frontend_dump.py).  This follows ui_widget.c's drawing rules:

* child origin = the running sum of the reference offsets down the tree (a parent's own bounds are not part of it,
  ui_widget.c widget_instance_render_recursive), + the child's own bounds (left, top) when it draws;
* a widget's background bitmap sits 1:1 at its bounds, frame 1 when it is a focused list item (else frame 0), wrapped
  when the bounds are larger than the bitmap;
* text sits at its bounds + the text offset, in the widget's font and ARGB colour (white when focused), left, right or
  centre justified; glyphs come from the font tag's 8-bit coverage (text/draw_string.c: x = cursor - origin_x,
  y = baseline - origin_y, baseline = line top + ascending height, advance = character width).

List contents that the game fills from code (profile names, map names, ...) are not drawn: only what the tags hold.

    python3 -I tools/hcu_frontend_reference.py UI.map OUT_DIR [--screen TAG_SUBSTRING ...] [--focus N]

Needs Pillow.  UI.map is the decompressed maps/ui.map (see tools/build_hcu_menu_assets.py).
"""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

from PIL import Image

TOOLS = Path(__file__).resolve().parent
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))
ROOT = TOOLS.parent
for extra in (ROOT / "submodules/halo-ps2/tools",):
    if str(extra) not in sys.path:
        sys.path.insert(0, str(extra))
import hcu_frontend_dump  # noqa: E402
from halo2ps2 import bitmaps, mapinfo  # noqa: E402
from halo2ps2.tagindex import TagIndex  # noqa: E402

CANVAS = (640, 480)
# The screens that make up the front end (a substring of the tag path picks them; the dump lists them all).
DEFAULT_SCREENS = (
    r"main_menu\main_menu",
    r"multiplayer_type_select\multiplayer_type_select_screen",
    r"split_screen\4way_profile_select\4way_start2join_screen",
    r"split_screen\4way_profile_select\qtr_screen_profile_select",
    r"split_screen\4way_profile_select\qtr_screen_profile_selected",
    r"settings_select\player_setup\player_profile_select_screen",
    r"settings_select\player_setup\player_profile_edit_screen",
    r"controller_edit\controller_options_screen",
    r"advanced_controls\advanced_controls_screen",
    r"color_edit\color_select_screen",
)


class Reference:
    def __init__(self, map_path: Path):
        self.map_path = map_path
        self.dump = hcu_frontend_dump.Dump(map_path)
        self.widgets = self.dump.widgets()
        self.by_lower = {path.lower(): path for path in self.widgets}
        self.header = mapinfo.read_header(map_path)
        self.index = TagIndex.read(map_path)
        with map_path.open("rb") as source:
            source.seek(self.header.tag_data_offset)
            self.region = source.read(self.header.tag_data_size)
        self.reader = bitmaps.file_reader(map_path)
        self.bitmap_cache: dict[str, list[Image.Image]] = {}
        self.font_cache: dict[str, dict] = {}

    # -- assets --------------------------------------------------------------------------------------------------
    def bitmap(self, path: str) -> list[Image.Image]:
        if path not in self.bitmap_cache:
            tag = next(e for e in self.index.entries if e.group == "bitm" and str(e.path) == path)
            frames = []
            for metadata in bitmaps.parse_images(self.region, self.index.base, tag.data_address):
                width, height, rgba = bitmaps.decode_level(metadata, bitmaps.read_pixels(metadata, self.reader))
                frames.append(Image.frombytes("RGBA", (width, height), rgba))
            self.bitmap_cache[path] = frames
        return self.bitmap_cache[path]

    def font(self, path: str) -> dict:
        if path in self.font_cache:
            return self.font_cache[path]
        tags = self.dump.tags
        tag_id, entry = tags.by_path[(path.lower(), "font")]
        b, r = tags.m.tag_off(entry), tags.region
        ascent, descent, leading_h, _leading_w = struct.unpack_from("<4h", r, b + 4)
        count, address = struct.unpack_from("<II", r, b + 124)        # characters block (after 4 style references)
        psize, _f, _o, pixel_address, _d = struct.unpack_from("<5I", r, b + 136)
        pixels = r[pixel_address - tags.m.base:pixel_address - tags.m.base + psize]
        glyphs = {}
        first = address - tags.m.base
        for i in range(count):
            code, advance, width, height, ox, oy = struct.unpack_from("<H5h", r, first + 20 * i)
            offset = struct.unpack_from("<i", r, first + 20 * i + 16)[0]
            glyphs[code] = (advance, width, height, ox, oy, offset)
        info = {"ascent": ascent, "descent": descent, "leading": leading_h, "glyphs": glyphs, "pixels": pixels}
        self.font_cache[path] = info
        return info

    # -- drawing -------------------------------------------------------------------------------------------------
    def draw_text(self, canvas: Image.Image, text: dict, box: tuple[int, int, int, int], focused: bool):
        string = text.get("string")
        if not string or text.get("font") is None:
            return
        font = self.font(text["font"])
        a, red, green, blue = text["argb"]
        color = (255, 255, 255) if focused else tuple(int(round(max(0.0, min(1.0, c)) * 255)) for c in (red, green, blue))
        width = sum(font["glyphs"].get(ord(ch), (0,))[0] for ch in string)
        x0, y0, x1, _y1 = box
        if text["justify"] == "right":
            cursor = x1 - width
        elif text["justify"] == "center":
            cursor = x0 + ((x1 - x0) - width) // 2
        else:
            cursor = x0
        baseline = y0 + font["ascent"]
        for ch in string:
            glyph = font["glyphs"].get(ord(ch))
            if glyph is None:
                continue
            advance, gw, gh, ox, oy, offset = glyph
            if gw > 0 and gh > 0 and offset >= 0:
                coverage = Image.frombytes("L", (gw, gh), font["pixels"][offset:offset + gw * gh])
                layer = Image.new("RGBA", (gw, gh), color + (255,))
                layer.putalpha(coverage)
                canvas.alpha_composite(layer, (cursor - ox, baseline - oy)) if cursor - ox >= 0 and baseline - oy >= 0 else None
            cursor += advance

    def draw_widget(self, canvas: Image.Image, path: str, ho: int, vo: int, origin: tuple[int, int],
                    focused: bool, focus: int, depth: int = 0):
        widget = self.widgets.get(self.by_lower.get(path.lower(), ""))
        if widget is None or depth > 12:
            return
        b = widget["bounds"]
        ox, oy = origin[0] + ho, origin[1] + vo
        left, top = b["left"] + ox, b["top"] + oy
        box = (left, top, left + b["width"], top + b["height"])
        if "bitmap" in widget:
            frames = self.bitmap(widget["bitmap"]["path"])
            frame = frames[1 if focused and len(frames) > 1 else 0]
            w, h = max(b["width"], 1), max(b["height"], 1)
            # texels sit 1:1 from the bounds' top left, wrapped when the bounds are larger than the bitmap
            tile = Image.new("RGBA", (w, h), (0, 0, 0, 0))
            for ty in range(0, h, frame.height):
                for tx in range(0, w, frame.width):
                    tile.paste(frame, (tx, ty))
            canvas.alpha_composite(tile.crop((max(0, -left), max(0, -top), min(w, CANVAS[0] - left), min(h, CANVAS[1] - top))),
                                   (max(left, 0), max(top, 0))) if left < CANVAS[0] and top < CANVAS[1] and left + w > 0 and top + h > 0 else None
        if "text" in widget:
            t = widget["text"]
            shifted = (box[0] + t["offset"][0], box[1] + t["offset"][1], box[2] + t["offset"][0], box[3] + t["offset"][1])
            self.draw_text(canvas, t, shifted, focused)
        is_list = widget["type"] in ("column_list", "spinner")
        for i, child in enumerate(widget.get("children", [])):
            self.draw_widget(canvas, child["widget"], child["left"], child["top"], (ox, oy),
                             focused=(is_list and i == focus), focus=focus, depth=depth + 1)

    def render(self, path: str, focus: int = 0) -> Image.Image:
        canvas = Image.new("RGBA", CANVAS, (0, 0, 0, 255))
        self.draw_widget(canvas, path, 0, 0, (0, 0), False, focus)
        return canvas


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("map", type=Path, help="decompressed ui.map")
    parser.add_argument("out", type=Path)
    parser.add_argument("--screen", action="append", help="tag path substring (default: the main front-end screens)")
    parser.add_argument("--focus", type=int, default=0, help="focused list item")
    args = parser.parse_args(argv)
    ref = Reference(args.map)
    args.out.mkdir(parents=True, exist_ok=True)
    wanted = args.screen or DEFAULT_SCREENS
    for needle in wanted:
        matches = [p for p in ref.widgets if needle.lower() in p.lower() and ref.widgets[p]["bounds"]["width"] >= 250]
        for path in sorted(matches)[:1] if args.screen is None else sorted(matches):
            name = path.replace("\\", "__")
            ref.render(path, args.focus).convert("RGB").save(args.out / f"{name}.png")
            print(path)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
