#!/usr/bin/env python3
"""Dump the retail front-end widget trees (``DeLa`` tags) of a decompressed Halo CE ``ui.map`` as JSON.

Every ``ui_widget_definition`` (see ``struct ui_widget_definition`` in halo-ce-universal port/linux/game/menu_tags.c,
size 0x3EC) is decoded into plain fields: type, bounds, flags, background bitmap, text list / font / colour /
justification, list flags and header / footer bitmaps, the game data inputs and event handlers, and the child and
conditional widget references with their offsets.  The PS2 menu layout extractor builds on this so each screen can be
checked against the retail tag data.

    python3 -I tools/hcu_frontend_dump.py UI.map [--json OUT.json] [--filter SUBSTRING] [--text]

``UI.map`` is the decompressed ``maps/ui.map`` from the retail XISO (tools/build_hcu_menu_assets.py extracts and
decompresses it with halo2ps2.mapinfo).
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
ROOT = TOOLS.parent
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))
import hcu_pause_menu  # noqa: E402  (Tags: tag table access shared with the pause screen extractor)

NONE_ID = 0xFFFFFFFF

WIDGET_TYPES = ("container", "text", "spinner", "column_list")
WIDGET_FLAGS = (
    "pass_unhandled_to_focused_child", "pause_game", "flash_bitmap", "up_down_tabs_children",
    "left_right_tabs_children", "up_down_tabs_items", "left_right_tabs_items", "no_focused_child",
    "pass_unhandled_to_all_children", "render_any_controller", "pass_handled_to_all_children",
    "main_menu_if_no_history", "tag_controller_index", "nifty_fx", "no_history",
)
LIST_FLAGS = ("items_in_code", "items_from_strings", "one_tooltip", "single_preview")
TEXT_FLAGS = ("editable", "password", "flashing", "no_focus_test")
ALIGNS = ("left", "right", "center")
EVENTS = (
    "a", "b", "x", "y", "black", "white", "left_trigger", "right_trigger",
    "up", "down", "left", "right", "start", "back", "left_thumb", "right_thumb",
    "stick_up", "stick_down", "stick_left", "stick_right",
    "right_stick_up", "right_stick_down", "right_stick_left", "right_stick_right",
    "created", "deleted",
)
HANDLER_FLAGS = (
    "close_current", "close_other", "close_all", "open", "reload_self", "reload_other",
    "focus", "run_function", "replace_self", "go_back", "run_script", "branch_on_fail",
)
CHILD_FLAGS = ("use_custom_controller_index",)
# ui_widget_event_handler_functions.c (event_handler_function_list.names)
FUNCTIONS = (
    "NULL", "list goto next item", "list goto previous item", "unused", "unused", "initialize sp level list solo",
    "initialize sp level list coop", "dispose sp level list", "solo level set map", "set difficulty", "start new game",
    "pause game restart at checkpoint", "pause game restart level", "pause game return to main menu",
    "clear multiplayer player joins", "join controller to mp game", "initialize net game server list",
    "start network game server", "dispose net game server list", "shutdown network game",
    "net game join from server list", "split screen game initialize", "coop game initialize", "main menu intialize",
    "mp type menu initialize", "pick play stage for quick start", "mp level list initialize", "mp level list dispose",
    "mp level select", "mp profiles list initialize", "mp profiles list dispose", "mp profile set for game",
    "swap player team", "net game join player", "player profile list initialize", "player profile list dispose",
    "3wide plyr prof set for game", "1wide plyr prof set for game", "mp profile begin editing", "mp profile end editing",
    "mp profile set game engine", "mp profile change name", "mp profile set ctf rules", "mp profile set koth rules",
    "mp profile set slayer rules", "mp profile set oddball rules", "mp profile set racing rules",
    "mp profile set player options", "mp profile set item options", "mp profile set indicator opts",
    "mp profile init game engine", "mp profile init name", "mp profile init ctf rules", "mp profile init koth rules",
    "mp profile init slayer rules", "mp profile init oddball rules", "mp profile init racing rules",
    "mp profile init player opts", "mp profile init item options", "mp profile init indicator opts",
    "mp profile save changes", "color picker menu initialize", "color picker menu dispose", "color picker select color",
    "player profile begin editing", "player profile end editing", "player profile change name",
    "player profile save changes", "plyr prf init cntl settings", "plyr prf init adv cntl set",
    "plyr prf save cntl settings", "plyr prf save adv cntl set", "mp game player quit", "main menu switch to solo game",
    "request del player profile", "request del playlist profile", "final del player profile",
    "final del playlist profile", "cancel profile delete", "create&edit playlist profile", "create&edit player profile",
    "net game speed start", "net game delay start", "net server accept conx", "net server defer start",
    "net server allow start", "disable if no xdemos", "run xdemos", "sp reset controller choices",
    "sp set p1 controller choice", "sp set p2 controller choice", "error if no network connection",
    "start server if none advertised", "net game unjoin player", "close if not editing profile",
    "exit to xbox dashboard", "new campaign chosen", "new campaign decision", "pop history stack once",
    "difficulty menu init", "begin music fade out", "new game if no plyr profiles",
)
# ui_widget_game_data_input_functions.c
GAME_DATA_INPUTS = (
    "NULL", "player settings menu update desc", "unused", "playlist settings menu update desc",
    "gametype select menu update desc", "multiplayer type menu update desc", "solo level select update",
    "difficulty menu update desc", "build number textbox only", "server list update",
    "network pregame status update", "splitscreen pregame status update", "net splitscreen prejoin players",
    "mp profile list update", "3wide player profile list update", "plyr prof edit select menu upd8",
    "player profile small menu update", "game settings lists text update", "solo game objective text",
    "color picker update", "game settings lists pic update", "main menu fake animate",
    "mp level select update", "get active plyr profile name", "get edit plyr profile name",
    "get edit game settings name", "get active plyr profile color", "mp set textbox map name",
    "mp set textbox game ruleset", "mp set textbox teams noteams", "mp set textbox score limit",
    "mp set textbox score limit type", "mp set bitmap for map", "mp set bitmap for ruleset",
    "mp set textbox", "mp edit profile set rule text", "system link status check", "mp game directions",
    "teams no teams bitmap update", "warn if diff will nuke saved game", "dim if no net cable",
)


def _name(table, index):
    return table[index] if 0 <= index < len(table) else f"#{index}"


def _flags(value, table):
    return [table[i] for i in range(len(table)) if value & (1 << i)]


class Dump:
    def __init__(self, map_path: Path):
        self.tags = hcu_pause_menu.Tags(map_path)
        self.r = self.tags.region
        self.m = self.tags.m

    # -- low level readers ---------------------------------------------------------------------------------------
    def block(self, address_offset):
        count, address = struct.unpack_from("<II", self.r, address_offset)
        return count, (address - self.m.base) if count else 0

    def cstring(self, offset, length=32):
        raw = self.r[offset:offset + length]
        return raw.split(b"\0", 1)[0].decode("latin1")

    def ref(self, offset):
        tag_id = self.tags.ref(offset)
        return None if tag_id is None else tag_id

    def ref_path(self, offset):
        tag_id = self.ref(offset)
        return None if tag_id is None else self.tags.path_of(tag_id)

    def strings(self, tag_id):
        entry = self.tags.entry(tag_id)
        base = self.m.tag_off(entry)
        count, address = struct.unpack_from("<II", self.r, base)
        out = []
        for i in range(count):
            element = address - self.m.base + 20 * i
            length, _a, _b, data = struct.unpack_from("<IIII", self.r, element)
            data -= self.m.base
            out.append(self.r[data:data + length].decode("utf-16-le", "replace").rstrip("\0"))
        return out

    def bitmap_frames(self, tag_id):
        entry = self.tags.entry(tag_id)
        base = self.m.tag_off(entry)
        count, first = self.block(base + 0x60)
        frames = []
        for i in range(count):
            _sig, width, height, _depth, kind, fmt = struct.unpack_from("<4s5H", self.r, first + 48 * i)
            frames.append({"w": width, "h": height, "type": kind, "format": fmt})
        return frames

    # -- widget --------------------------------------------------------------------------------------------------
    def widget(self, tag_id):
        entry = self.tags.entry(tag_id)
        r, b = self.r, self.m.tag_off(entry)
        wtype, controller = struct.unpack_from("<hh", r, b)
        top, left, bottom, right = struct.unpack_from("<4h", r, b + 0x24)
        flags, auto_close, fade = struct.unpack_from("<Iii", r, b + 0x2C)
        out = {
            "tag": tag_id & 0xFFFF,
            "path": str(entry.path),
            "type": _name(WIDGET_TYPES, wtype),
            "controller": controller,
            "name": self.cstring(b + 4),
            "bounds": {"left": left, "top": top, "width": right - left, "height": bottom - top},
            "flags": _flags(flags, WIDGET_FLAGS),
            "auto_close_ms": auto_close,
            "fade_ms": fade,
        }
        background = self.ref(b + 0x38)
        if background is not None:
            out["bitmap"] = {"path": self.tags.path_of(background), "frames": self.bitmap_frames(background)}
        text_list = self.ref(b + 0xEC)
        font = self.ref(b + 0xFC)
        if text_list is not None or font is not None:
            a, red, green, blue = struct.unpack_from("<4f", r, b + 0x10C)
            just, tflags = struct.unpack_from("<hH", r, b + 0x11C)
            index, text_ho, text_vo = struct.unpack_from("<3h", r, b + 0x12E)
            text = {"font": None if font is None else self.tags.path_of(font),
                    "argb": [a, red, green, blue],
                    "justify": _name(ALIGNS, just),
                    "flags": _flags(tflags, TEXT_FLAGS),
                    "index": index,
                    "offset": [text_ho, text_vo]}
            if text_list is not None:
                strings = self.strings(text_list)
                text["list"] = self.tags.path_of(text_list)
                text["list_count"] = len(strings)
                if 0 <= index < len(strings):
                    text["string"] = strings[index]
            out["text"] = text
        list_flags = struct.unpack_from("<I", r, b + 0x150)[0]
        if wtype in (2, 3) or list_flags:
            info = {"flags": _flags(list_flags, LIST_FLAGS)}
            for label, off_ref, off_bounds in (("header", 0x154, 0x174), ("footer", 0x164, 0x17C)):
                bitmap = self.ref(b + off_ref)
                if bitmap is not None:
                    t, l, bt, rt = struct.unpack_from("<4h", r, b + off_bounds)
                    info[label] = {"bitmap": self.tags.path_of(bitmap),
                                   "bounds": {"left": l, "top": t, "width": rt - l, "height": bt - t}}
            description = self.ref_path(b + 0x1A4)
            if description:
                info["extended_description"] = description
            out["list"] = info
        inputs_count, inputs = self.block(b + 0x48)
        if inputs_count:
            out["game_data_inputs"] = [
                _name(GAME_DATA_INPUTS, struct.unpack_from("<H", r, inputs + 0x24 * i)[0]) for i in range(inputs_count)]
        handlers_count, handlers = self.block(b + 0x54)
        if handlers_count:
            handler_list = []
            for i in range(handlers_count):
                at = handlers + 0x48 * i
                hflags, event, function = struct.unpack_from("<Ihh", r, at)
                handler = {"event": _name(EVENTS, event), "flags": _flags(hflags, HANDLER_FLAGS),
                           "function": _name(FUNCTIONS, function)}
                widget = self.ref_path(at + 8)
                if widget:
                    handler["widget"] = widget
                sound = self.ref_path(at + 24)
                if sound:
                    handler["sound"] = sound
                script = self.cstring(at + 40)
                if script:
                    handler["script"] = script
                handler_list.append(handler)
            out["handlers"] = handler_list
        conditional_count, conditional = self.block(b + 0x2D4)
        if conditional_count:
            out["conditional"] = []
            for i in range(conditional_count):
                at = conditional + 0x50 * i
                widget = self.ref_path(at)
                if widget:
                    out["conditional"].append({"widget": widget, "flags": struct.unpack_from("<I", r, at + 0x30)[0]})
        child_count, children = self.block(b + 0x3E0)
        if child_count:
            out["children"] = []
            for i in range(child_count):
                at = children + 0x50 * i
                widget = self.ref_path(at)
                if widget is None:
                    continue
                cflags = struct.unpack_from("<I", r, at + 0x30)[0]
                controller_index, vo, ho = struct.unpack_from("<3h", r, at + 0x34)
                out["children"].append({"widget": widget, "name": self.cstring(at + 0x10), "flags": _flags(cflags, CHILD_FLAGS),
                                        "controller": controller_index, "left": ho, "top": vo})
        return out

    def widgets(self):
        return {str(entry.path): self.widget(tag_id)
                for tag_id, entry in self.m.by_id.items() if entry.group == "DeLa"}

    def string_lists(self):
        return {str(entry.path): self.strings(tag_id)
                for tag_id, entry in self.m.by_id.items() if entry.group == "ustr"}


def format_text(dump, widgets, needle):
    lines = []
    for path, w in sorted(widgets.items(), key=lambda item: item[1]["tag"]):
        if needle and needle.lower() not in path.lower():
            continue
        b = w["bounds"]
        lines.append(f"[{w['tag']}] {path}")
        lines.append(f"  type={w['type']} bounds=L{b['left']},T{b['top']},{b['width']}x{b['height']} flags={'|'.join(w['flags'])}")
        if "bitmap" in w:
            lines.append(f"  bg={w['bitmap']['path']} {[(f['w'], f['h']) for f in w['bitmap']['frames']]}")
        if "text" in w:
            t = w["text"]
            lines.append(f"  text list={t.get('list')} idx={t['index']} just={t['justify']} off={t['offset']} "
                         f"font={t['font']} argb={t['argb']} string={t.get('string')!r}")
        for h in w.get("handlers", []):
            lines.append(f"  on {h['event']}: {'|'.join(h['flags'])} FN={h['function']} {h.get('widget', '')} {h.get('script', '')}")
        for c in w.get("children", []):
            lines.append(f"  child ({c['left']},{c['top']}): {c['widget']}")
    return "\n".join(lines)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("map", type=Path, help="decompressed ui.map")
    parser.add_argument("--json", type=Path, help="write the dump here (default: stdout)")
    parser.add_argument("--filter", default="", help="only widgets whose tag path contains this text")
    parser.add_argument("--text", action="store_true", help="print a readable tree instead of JSON")
    args = parser.parse_args(argv)
    dump = Dump(args.map)
    widgets = dump.widgets()
    if args.text:
        print(format_text(dump, widgets, args.filter))
        return 0
    selected = {p: w for p, w in widgets.items() if args.filter.lower() in p.lower()}
    text = json.dumps({"widgets": selected, "strings": dump.string_lists()}, indent=1, sort_keys=True)
    if args.json:
        args.json.write_text(text + "\n")
    else:
        print(text)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
