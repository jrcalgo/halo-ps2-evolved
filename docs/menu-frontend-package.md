# Retail front-end package (`menu_frontend.bin`, magic `HFE1`)

Built at ISO-build time by `tools/hcu_frontend_layout.py` from the retail XISO's `ui.map` (retail assets are never
tracked). Loaded by the PS2 menu from `D:\packages\menu_frontend.bin` (disc name `MFRONT.BIN` on the OPL image, like
`MTEX.BIN`). Everything is little endian. The runtime (`src/stream/hcu_menu_ui.c`) replays each screen's draw ops on the
640x480 retail canvas, mapped to the 512x448 frame.

`python3 tools/hcu_frontend_layout.py XISO --out menu_frontend.bin [--dump] [--preview-dir DIR]` builds it;
`--package menu_frontend.bin --preview-dir DIR` renders every screen at 640x480 straight from the package bytes (focus on
row 0, the package's own PSMT8 data, palettes and fonts) so the runtime's expected output can be inspected.
`--header-only` rewrites `src/stream/hcu_menu_screens.h` (the screen ids, no retail data; checked in).

## Layout

```
header (128 bytes)
  char     magic[4] = "HFE1"
  u32      version = 1
  u32      n_bitmaps, n_frames, n_fonts, n_lists, n_screens, n_ops, n_names   (7 x u32)
  u32      off_bitmaps, off_frames, off_fonts, off_lists, off_screens, off_ops, off_names, off_blob  (8 x u32)
  u32      total_bytes
  (zero padding to 128 bytes)
bitmaps[n_bitmaps]     8 bytes : u16 first_frame, u16 frame_count, u16 name (index into names), u16 flags
                                 flags bit0 = streamed (see "Streamed bitmaps")
frames[n_frames]      32 bytes : u16 w, h              retail frame size (the tiling period on the canvas)
                                 u16 sw, sh             stored size: sw a power of two >= 128, sh a multiple of 8
                                 u32 pix_off            sw*sh PSMT8 indices, offset from off_blob (solid: 0)
                                 u32 clut_off           1024-byte CT32 palette in the GS PSMT8 storage order (CSM1, as
                                                        tools/build_hcu_menu_assets.py quantize_t8/quantize_rgba), alpha
                                                        0..0x80 as on the GS, offset from off_blob
                                 u16 pages              GS pages the stored frame occupies: (sw/128) * ceil(sh/64)
                                 u16 flags              bit0 = solid colour, bit1 = vertical gradient (see below)
                                 u16 cx, cy, cw, ch     the part of the retail frame the stored data shows (retail pixels);
                                                        the rest of the frame is transparent
                                 u16 tw, th             size in texels of the stored picture, at texel (0,0) of the
                                                        stored (sw x sh) texture: the (cw x ch) crop resampled to tw x th
fonts[n_fonts]        32 bytes : u16 ascent, u16 descent, u16 leading, u16 glyph_count
                                 u16 atlas_w, u16 atlas_h  (8-bit coverage, atlas_w = 256, atlas_h a power of two)
                                 u32 glyph_off          glyph_count * 16 bytes (off_blob relative)
                                 u32 atlas_off          atlas_w*atlas_h bytes of 8-bit coverage (off_blob relative)
                                 u16 name               font tag leaf ("large_ui" ...), index into names
                                 i16 leading_w          the font tag's leading width (the retail renderer adds it to the
                                                        line start; 0 in the retail fonts)
                                 u16 pad[4]
  glyph (16 bytes): u16 code, i16 advance, u16 x, u16 y, u16 w, u16 h, i16 origin_x, i16 origin_y
  glyphs are the codes 32..126 the font tag defines, in code order; w = h = 0 for blanks
lists[n_lists]         8 bytes : u32 first_string_off (off_blob relative), u16 count, u16 name   (a retail `ustr` tag)
  strings: in the blob at first_string_off: count entries of { u16 length (bytes), char text[length] } (Latin-1, no
  terminator, characters above 0xFF become '?'), packed back to back; the runtime walks them once at load into a
  pointer table. Strings may contain "\r\n" line breaks and icon tokens such as "%a-button" (the retail text renderer
  substitutes the button icon); neither is rewritten.
screens[n_screens]    24 bytes : u16 id (SCREENS index), u16 name (names index of the constant, e.g. "TITLE"),
                                 u16 width, u16 height (640x480),
                                 u32 first_op, u32 op_count,
                                 u32 set_off             off_blob relative: set_count u16 frame indices (into frames[])
                                                         that must be resident for the screen
                                 u16 set_count, u16 pad
ops[n_ops]            28 bytes : u8 kind (0 bitmap, 1 text, 2 solid rect), u8 depth (nesting depth, 0 = the screen)
                                 i16 item   row of the enclosing list/spinner child (the child's index), or -1
                                 i16 x0, y0, x1, y1      bounds on the 640x480 canvas, every parent offset applied
                                 u16 tag                  index into names: leaf of the widget tag path (override key)
                                 u16 a, u16 b             bitmap / solid: a = bitmap index, b = frame shown when idle (0)
                                                          text: a = list index, b = string index; 0xFFFF in either means
                                                          "no string in the tag" (the game fills the text from code: the
                                                          runtime supplies it by `tag`)
                                 u16 font                 text: font index (bitmap / solid: 0xFFFF)
                                 u32 argb                 text colour 0xAARRGGBB (idle); solid rect colour
                                 u8  just (0 left, 1 right, 2 center), u8 text_flags, u8 flags, u8 pad
                                 text_flags bit0 editable, bit1 password, bit2 flashing (alpha pulses), bit3 no_focus_test
                                 flags bit0: draws the focus frame (frame 1) when `item` is the focused row
                                       bit1: text turns white when `item` is the focused row
                                       bit2: a spinner's header arrow (the left arrow; frame 1 while it was just pressed)
                                       bit3: a spinner's footer arrow (the right arrow; frame 1 while it was just pressed)
names[n_names]         u16 length + chars each, packed (like strings), indexed by position
blob                   pixel data, palettes, glyphs, atlases, strings, screen sets; the blob starts 16-byte aligned and
                       every pixel / palette / glyph / atlas item inside it is 16-byte aligned (strings and sets 4)
```

Record sizes: bitmaps 8, frames 32, fonts 32, lists 8, screens 24, ops 28 (1+1+2+8+2+2+2+2+4+4 = 28 with the
`just/text_flags/flags/pad` bytes counted in the last 4). The tables follow the header back to back in the order
bitmaps, frames, fonts, lists, screens, ops, names (each starts 4-byte aligned), then the blob.

## Semantics (from ui_widget.c)

* A widget's position = the running sum of the reference (left, top) offsets down the tree, plus the widget's own bounds
  (left, top) when it draws. A parent's own bounds are NOT part of the offset its children inherit
  (`widget_instance_render_recursive`; `tools/hcu_frontend_reference.py` had this wrong and was fixed).
* A widget background bitmap sits 1:1 at its bounds, wrapped (tiled) when the bounds are larger than the bitmap. The
  runtime draws `x1-x0` by `y1-y0` of it, repeating by the frame's retail `w` and `h`; each tile shows the stored
  picture (cropped at `cx,cy,cw,ch`, `tw x th` texels stretched over `cw x ch` canvas pixels). 1x1 and empty bounds
  are not emitted.
* A list child's frame is 1 and its text white when that child is the focused row (flags bit0/bit1, set only on the op of
  the direct child's own bitmap / text; its descendants carry `item` = the enclosing row without focus flags, so the
  runtime can hide or move them per row). The 3-wide lists (profiles, maps, gametypes, colours) focus their centre child
  (row 1); the preview tool uses row 0 unless `--focus` says otherwise.
* Text is drawn only for `text` widgets and for spinners without children (their selected string; no text offset). A
  text widget's box is its bounds plus its text offsets (op bounds already include them). Text whose colour alpha is 0 is
  invisible in retail (the art carries the label, for example the four title items): the op is kept for its string and
  the runtime must not draw an op whose `argb` alpha is 0. A text colour of 1,1,1
  is white regardless of focus; the colour alpha multiplies the widget fade.
* Glyphs are drawn at `x = cursor - origin_x`, `y = baseline - origin_y`, `baseline = box top + ascent`, the cursor
  advancing by `advance`; justification uses the line's summed advance within `x0..x1`. Lines break at `\n` (`\r` is
  ignored); the line pitch is `ascent + descent + leading`. There is no word wrap.
* A spinner draws its header and footer arrows (ops with flags bit2 / bit3) at the spinner's offset plus the arrow
  bounds, before its children; a column list draws its extended description widget (the panel beside it) first, at the
  list's offset, then its children. For lists with `items_in_code` (the server list) the template child rows are
  emitted; the runtime fills and repeats them.
* Colours: the ARGB floats of the widget (0..1) are stored as bytes.
* Solid single-frame bitmaps (`blue`, `white`, `black`, `semi_transparent_grey`) are emitted as kind 2 ops whose `argb`
  is the texel colour; their frame record is also present (flag bit0).

### Frame kinds

* Solid (flags bit0): every texel identical (or fully transparent); `pix_off` unused, `clut_off` points at 4 bytes RGBA
  (alpha 0..255). `pages` = 0.
* Gradient (flags bit1): a retail bitmap at most 8 pixels wide and 64+ tall whose columns agree (the full-screen
  `gradient`, 4x512). `pix_off` points at `u16 key_count, u16 pad` then `key_count` keys of
  `{u16 y, u16 pad, u8 r, g, b, a}` (8 bytes, a = 0..255). Colours are linearly interpolated between consecutive keys
  (a step is two keys at the same y; zero-height pairs are skipped); a key's colour is at the top edge of row `y`. The
  gradient fills the widget's bounds width, starting at retail row 0 (rows 0..y1-y0 are used, not stretched). The runtime
  draws one Gouraud strip per key pair. `pages` = 0.
* Pixel (flags 0): PSMT8 with a 256-entry CT32 palette (alpha 0..0x80 on the GS; soft-alpha art keeps its alpha in the
  palette, cut-out art has index 0 or another entry with alpha 0, and the texels outside `tw x th` hold a fully
  transparent entry).

## Reductions and budgets

The resident set of one screen (`sets`: every frame of every bitmap the screen's ops use, streamed bitmaps contributing
frame 0 only) must fit **140 GS pages** (the builder prints each screen and fails above 150). The builder applies, in
this order, and logs which it applied:

* (a) the multiplayer map pictures (`mp_map_grafix`) and gametype pictures (`game_type_grafix`) keep only their top-left
  140x114 (retail pads the rest) resized to 128x112 (`sh` = 112, a multiple of 8, `pages` = 1 x 2);
* (c) every other bitmap is cropped losslessly to the non-transparent bounding box shared by all its frames, further
  limited to the largest (width, height) any op's bounds can show (the crop rect is `cx,cy,cw,ch`);
* (b) *streamed bitmaps*: a bitmap with at least 3 frames and more than 24 pages in all, or with 8+ frames, is flagged
  (bitmaps flags bit0) and only its frame 0 is in the screen sets; the runtime uploads the frame it needs (the focused
  one +-1) on demand from the package file. A streamed frame is downscaled by 2 (repeatedly) until it fits 16 pages;
  `w,h` stay the retail size, so the runtime stretches `tw x th` texels over `cw x ch` pixels. Streamed today:
  `colors_sm`, `player_color_marine_large`, `controller_graphix`, `config_controller`, `profile_options`, `mp_options`,
  `gametype_options`, `rules_options`; their later frames are stored in the package but not in any set;
* (d) if a screen is still over 140 pages, its largest non-streamed bitmap is halved until it fits (not needed for the
  current screens).

The peak a screen needs is its set plus two more frames of its largest streamed bitmap.

## Screens

`SCREENS` in `tools/hcu_frontend_layout.py` assigns ids (0.. in table order) from tag paths under `ui\shell\`;
`src/stream/hcu_menu_screens.h` (generated by `--header-only`) carries the same numbers as `HCU_MENU_SCREEN_<NAME>` plus
`HCU_MENU_SCREEN_COUNT`. Screens that retail opens only by an event handler (modal dialogs, pure screens) are listed
explicitly there; campaign, solo, coop, demos and bink screens are not included. Every `ustr` tag of `ui.map`
(122 lists) is in `lists[]` in tag-path order (case-insensitive sort) (text ops index them by position; names are the tag leaf).
