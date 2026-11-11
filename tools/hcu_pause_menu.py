#!/usr/bin/env python3
"""Extract the retail multiplayer pause screen from a Halo CE multiplayer map (taken from the retail XISO at build time).

The screen is a tree of ``DeLa`` widgets (ui_widget_definition, see ui_widget.c in halo-ce-universal): the
``ui\\shell\\multiplayer_game\\pause_game\\{1,2,4}p_pause_game`` screens, each with a dim, the three-piece dialog, the
RESUME GAME / LEAVE GAME list and the A/B button key. This resolves every widget the way ui_widget.c draws it
(widget_instance_render_recursive, widget_instance_render_text_box) into a flat list of draw operations in the pane's
own pixels, in draw order:

    bitmap  path, sequence frame, x0 y0 x1 y1 (the widget's bounds with every parent offset applied; the bitmap's
            texels sit 1:1 from the bounds' top left, wrapped when the bounds are larger)
    text    string, font path, argb colour, justification, flags, x0 y0 x1 y1 (bounds + the text box offset)

A list item's frame and text colour depend on focus (ui_widget.c: the focused child shows frame 1 and white text),
so those ops carry ``item`` (the list row) and are emitted for both states.

    python3 tools/hcu_pause_menu.py MAP.map [--json OUT.json] [--c-header OUT.h]
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HALO_TOOLS = ROOT / "submodules/halo-ps2/tools"
if str(HALO_TOOLS) not in sys.path:
    sys.path.insert(0, str(HALO_TOOLS))
from halo2ps2 import texconv  # noqa: E402

SCREENS = {
    "1p": r"ui\shell\multiplayer_game\pause_game\1p_pause_game",
    "2p": r"ui\shell\multiplayer_game\pause_game\2p_pause_game",
    "4p": r"ui\shell\multiplayer_game\pause_game\4p_pause_game",
}
WIDGET_TEXT_BOX, WIDGET_COLUMN_LIST = 1, 3
TEXT_FLASHING = 0x1          # _text_box_flashing_text_bit (bit 0 of text_box_flags)
NONE_ID = 0xFFFFFFFF


class PauseMenuError(ValueError):
    pass


class Tags:
    def __init__(self, map_path: Path):
        self.m = texconv.MapData.open(Path(map_path))
        self.region = self.m.region
        self.by_path = {}
        for tag_id, entry in self.m.by_id.items():
            self.by_path[(str(entry.path).lower(), entry.group)] = (tag_id, entry)

    def entry(self, tag_id):
        return self.m.by_id.get(tag_id)

    def path_of(self, tag_id):
        entry = self.entry(tag_id)
        return str(entry.path) if entry is not None else None

    def ref(self, offset):
        """A tag_reference at ``offset``: (group, tag id or None)."""
        _group, _name, _len, tag_id = struct.unpack_from("<4sIiI", self.region, offset)
        return None if tag_id == NONE_ID else tag_id

    def ustr(self, tag_id, index):
        entry = self.entry(tag_id)
        if entry is None or entry.group != "ustr":
            raise PauseMenuError("string list tag missing")
        base = self.m.tag_off(entry)
        count, address = struct.unpack_from("<II", self.region, base)
        if not 0 <= index < count:
            raise PauseMenuError("string index outside the list")
        element = address - self.m.base + 20 * index
        length, _a, _b, data = struct.unpack_from("<IIII", self.region, element)
        data -= self.m.base
        return self.region[data:data + length].decode("utf-16-le").rstrip("\0")


def widget(tags: Tags, tag_id, ho, vo, offset, ops, state):
    """Mirror widget_instance_render_recursive for one widget (children by their reference offsets)."""
    entry = tags.entry(tag_id)
    if entry is None or entry.group != "DeLa":
        raise PauseMenuError("child widget is not a DeLa tag")
    r, base = tags.region, tags.m.tag_off(entry)
    wtype, _ctl = struct.unpack_from("<hh", r, base)
    top, left, bottom, right = struct.unpack_from("<4h", r, base + 0x24)
    flags = struct.unpack_from("<I", r, base + 0x2C)[0]
    ox, oy = offset[0] + ho, offset[1] + vo
    item = state.get("item", -1)
    bitmap = tags.ref(base + 0x38)
    if bitmap is not None:
        ops.append({"k": "bitmap", "path": tags.path_of(bitmap), "item": item,
                    "frame": 0, "x0": left + ox, "y0": top + oy, "x1": right + ox, "y1": bottom + oy})
    if wtype == WIDGET_TEXT_BOX:
        strings = tags.ref(base + 0xEC)
        font = tags.ref(base + 0xFC)
        if strings is not None and font is not None:
            a, red, green, blue = struct.unpack_from("<4f", r, base + 0x10C)
            just, tflags = struct.unpack_from("<hH", r, base + 0x11C)
            index, text_ho, text_vo = struct.unpack_from("<3h", r, base + 0x12E)
            text = tags.ustr(strings, index)
            if text:
                ops.append({"k": "text", "item": item, "string": text, "font": tags.path_of(font),
                            "color": [a, red, green, blue], "just": just, "flags": tflags,
                            "x0": left + ox + text_ho, "y0": top + oy + text_vo,
                            "x1": right + ox + text_ho, "y1": bottom + oy + text_vo})
    count, address = struct.unpack_from("<II", r, base + 0x3E0)
    first = address - tags.m.base
    for i in range(count):
        child = first + 0x50 * i
        child_id = tags.ref(child)
        if child_id is None:
            continue
        # child reference (0x50 bytes): widget ref, name[32], flags, controller index, vertical, horizontal offset
        child_vo, child_ho = struct.unpack_from("<2h", r, child + 0x36)
        sub = dict(state)
        if wtype == WIDGET_COLUMN_LIST:
            sub["item"] = i
        widget(tags, child_id, child_ho, child_vo, (ox, oy), ops, sub)


def extract(map_path: Path):
    tags = Tags(map_path)
    out = {}
    for name, path in SCREENS.items():
        key = (path.lower(), "DeLa")
        if key not in tags.by_path:
            raise PauseMenuError(f"{path} is not in {map_path}")
        tag_id, _entry = tags.by_path[key]
        ops = []
        widget(tags, tag_id, 0, 0, (0, 0), ops, {})
        entry = tags.entry(tag_id)
        base = tags.m.tag_off(entry)
        top, left, bottom, right = struct.unpack_from("<4h", tags.region, base + 0x24)
        out[name] = {"space": [right - left, bottom - top], "ops": ops}
    return out


def _c_string(text: str) -> str:
    out = []
    for ch in text:
        code = ord(ch)
        if ch in '"\\':
            out.append("\\" + ch)
        elif 32 <= code < 127:
            out.append(ch)
        else:
            out.append(f"\\x{code:x}\"L\"")     # end the literal so a following hex digit is not swallowed
    return "".join(out)


def c_header(layout) -> str:
    """The layout as a C header for port/ps2/src/ps2_pause_menu.c: one op table per pane size."""
    lines = ["/* Generated by tools/hcu_pause_menu.py from the retail multiplayer pause screens. Do not edit. */",
             "#ifndef HCU_PAUSE_MENU_LAYOUT_H", "#define HCU_PAUSE_MENU_LAYOUT_H", "",
             "#define PAUSE_OP_BITMAP 0", "#define PAUSE_OP_TEXT 1", "",
             "struct pause_menu_op {",
             "\tshort kind, item, x0, y0, x1, y1, justification, text_flags;",
             "\tchar const *path;        /* bitmap tag name, or the text's font tag name */",
             "\twchar_t const *text;",
             "\tfloat argb[4];", "};", "",
             "struct pause_menu_screen {", "\tshort width, height, count;", "\tstruct pause_menu_op const *ops;", "};", ""]
    for name in ("1p", "2p", "4p"):
        screen = layout[name]
        lines.append(f"static const struct pause_menu_op pause_menu_ops_{name}[] = {{")
        for op in screen["ops"]:
            if op["k"] == "bitmap":
                lines.append(f'\t{{ PAUSE_OP_BITMAP, {op["item"]}, {op["x0"]}, {op["y0"]}, {op["x1"]}, {op["y1"]}, 0, 0, '
                             f'"{op["path"].replace(chr(92), chr(92) * 2)}", 0, {{ 1, 1, 1, 1 }} }},')
            else:
                a, r, g, b = op["color"]
                lines.append(f'\t{{ PAUSE_OP_TEXT, {op["item"]}, {op["x0"]}, {op["y0"]}, {op["x1"]}, {op["y1"]}, {op["just"]}, '
                             f'{op["flags"]}, "{op["font"].replace(chr(92), chr(92) * 2)}", L"{_c_string(op["string"])}", '
                             f'{{ {a!r}f, {r!r}f, {g!r}f, {b!r}f }} }},')
        lines.append("};")
        lines.append("")
    lines.append("static const struct pause_menu_screen pause_menu_screens[3] = {")
    for name in ("1p", "2p", "4p"):
        screen = layout[name]
        lines.append(f"\t{{ {screen['space'][0]}, {screen['space'][1]}, "
                     f"(short)(sizeof pause_menu_ops_{name} / sizeof pause_menu_ops_{name}[0]), pause_menu_ops_{name} }},")
    lines.append("};")
    lines.append("")
    lines.append("#endif")
    return "\n".join(lines) + "\n"


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("map", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--c-header", type=Path, help="write the layout as a C header for the PS2 pause menu")
    args = parser.parse_args(argv)
    layout = extract(args.map)
    if args.c_header:
        args.c_header.parent.mkdir(parents=True, exist_ok=True)
        args.c_header.write_text(c_header(layout))
        return 0
    text = json.dumps(layout, indent=1, sort_keys=True)
    if args.json:
        args.json.write_text(text + "\n")
    else:
        print(text)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
