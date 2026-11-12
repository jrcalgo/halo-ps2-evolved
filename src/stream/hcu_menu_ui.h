#ifndef HCU_MENU_UI_H
#define HCU_MENU_UI_H

/* Retail front-end layer: replays the screens of menu_frontend.bin (docs/menu-frontend-package.md, built from the
 * retail ui.map by tools/hcu_frontend_layout.py) on the 640x480 retail canvas, mapped onto the 512x448 frame.
 * The package reader, string and tag lookups and the VRAM planner are plain C (host-tested); the GS upload and draw
 * code is EE only. Screen logic (focus, spinner values, dynamic text) stays in hcu_main_menu.c and reaches the layer
 * through a view: a focused row and an override hook keyed by each op's `tag`. */

#include <stddef.h>
#include <stdint.h>

#include "stream/hcu_menu_screens.h"

#define HCU_FE_CANVAS_W 640
#define HCU_FE_CANVAS_H 480
#define HCU_FE_NONE 0xFFFFu

typedef struct hcu_fe_bitmap {
	uint16_t first_frame, frame_count, name, flags;
} hcu_fe_bitmap;
typedef struct hcu_fe_frame {
	uint16_t w, h, sw, sh;
	uint32_t pix_off, clut_off;
	uint16_t pages, flags, cx, cy, cw, ch, tw, th;
} hcu_fe_frame;
typedef struct hcu_fe_font {
	uint16_t ascent, descent, leading, glyph_count, atlas_w, atlas_h;
	uint32_t glyph_off, atlas_off;
	uint16_t name;
	int16_t leading_w;
	uint16_t pad[4];
} hcu_fe_font;
typedef struct hcu_fe_glyph {
	uint16_t code;
	int16_t advance;
	uint16_t x, y, w, h;
	int16_t origin_x, origin_y;
} hcu_fe_glyph;
typedef struct hcu_fe_list {
	uint32_t first_string_off;
	uint16_t count, name;
} hcu_fe_list;
typedef struct hcu_fe_screen {
	uint16_t id, name, width, height;
	uint32_t first_op, op_count, set_off;
	uint16_t set_count, pad;
} hcu_fe_screen;
typedef struct hcu_fe_op {
	uint8_t kind, depth;
	int16_t item;
	int16_t x0, y0, x1, y1;
	uint16_t tag, a, b, font;
	uint32_t argb;
	uint8_t just, text_flags, flags, pad;
} hcu_fe_op;

enum { HCU_FE_BITMAP_STREAMED = 1 };
enum { HCU_FE_FRAME_SOLID = 1, HCU_FE_FRAME_GRADIENT = 2 };
enum { HCU_FE_OP_BITMAP = 0, HCU_FE_OP_TEXT = 1, HCU_FE_OP_SOLID = 2 };
enum { HCU_FE_OPF_FOCUS_FRAME = 1, HCU_FE_OPF_FOCUS_WHITE = 2, HCU_FE_OPF_ARROW_LEFT = 4, HCU_FE_OPF_ARROW_RIGHT = 8 };
enum { HCU_FE_JUST_LEFT = 0, HCU_FE_JUST_RIGHT = 1, HCU_FE_JUST_CENTER = 2 };

/* Reads `bytes` of the package file at `file_offset` into `dst`; 0 on success. */
typedef int (*hcu_menu_ui_read_fn)(void *user, uint32_t file_offset, void *dst, uint32_t bytes);

typedef struct hcu_menu_ui {
	const uint8_t *data;     /* the package, or in streamed mode its header and tables */
	size_t size;             /* the package's size in bytes */
	uint32_t n_bitmaps, n_frames, n_fonts, n_lists, n_screens, n_ops, n_names;
	const hcu_fe_bitmap *bitmaps;
	const hcu_fe_frame *frames;
	const hcu_fe_font *fonts;
	const hcu_fe_list *lists;
	const hcu_fe_screen *screens;
	const hcu_fe_op *ops;
	const uint8_t *blob;
	uint32_t *name_off;       /* offset of each name's length word from `data` */
	uint32_t *string_first;   /* per list: index of its first string in string_off */
	uint32_t *string_off;     /* offset of each string's length word from `data`, all lists in order */
	/* Streamed mode (hcu_menu_ui_open_stream): the picture data (pixels and palettes, nearly all of the package) stays
	 * in the file and is read when a frame is uploaded; only the tables, the fonts, strings and screen sets (the blob
	 * from `tail_from` on) and the solid colours and gradient keys are held. */
	hcu_menu_ui_read_fn read;
	void *read_user;
	uint32_t blob_off, tail_from;
	const uint8_t *tail;
	uint8_t **small;          /* per frame: its solid colour or gradient keys, NULL for pixel frames */
	uint8_t *upload;          /* streamed mode: one frame's pixels and palette, 64-byte aligned inside `upload_alloc` */
	uint8_t *upload_alloc;
	uint32_t max_frame_bytes;
	uint8_t *owned_head, *owned_tail;
} hcu_menu_ui;

/* Validates the package and builds the lookup tables (allocates). Returns 0, or -1 if it is not a version 1 package or
 * any table or blob range is out of bounds. `data` must stay valid, 4-byte aligned, until hcu_menu_ui_close. */
int hcu_menu_ui_open(hcu_menu_ui *ui, const void *data, size_t size);
/* The same for a package of `total_size` bytes that stays in its file: reads the tables and the small parts through
 * `read` now and a frame's pictures when it is uploaded (`read` must stay valid until close). Returns 0 or -1. */
int hcu_menu_ui_open_stream(hcu_menu_ui *ui, uint32_t total_size, hcu_menu_ui_read_fn read, void *user);
void hcu_menu_ui_close(hcu_menu_ui *ui);
/* The blob bytes at `offset` (a font, a string, a screen set), NULL when they are not held. */
const uint8_t *hcu_menu_ui_blob(const hcu_menu_ui *ui, uint32_t offset);
/* A solid frame's colour (4 bytes RGBA) or a gradient frame's keys. */
const uint8_t *hcu_menu_ui_frame_small(const hcu_menu_ui *ui, unsigned frame);

/* Text of a name / string; the pointer is not terminated, `length` receives its size. NULL when out of range. */
const char *hcu_menu_ui_name(const hcu_menu_ui *ui, unsigned name, unsigned *length);
const char *hcu_menu_ui_string(const hcu_menu_ui *ui, unsigned list, unsigned index, unsigned *length);
/* Lookups by the retail tag leaf. -1 when absent. `find_name` compares a case-sensitive exact leaf. */
int hcu_menu_ui_find_name(const hcu_menu_ui *ui, const char *name);
int hcu_menu_ui_find_list(const hcu_menu_ui *ui, const char *name);
int hcu_menu_ui_find_bitmap(const hcu_menu_ui *ui, const char *name);
int hcu_menu_ui_name_is(const hcu_menu_ui *ui, unsigned name, const char *text);
/* The PS2 face button cell (0 cross, 1 circle, 2 square, 3 triangle) standing for the retail Xbox button picture of this
 * bitmap (a, b, x, y and the small a, b), or -1 for any other bitmap. */
int hcu_menu_ui_pad_button(const hcu_menu_ui *ui, unsigned bitmap);

const hcu_fe_screen *hcu_menu_ui_screen(const hcu_menu_ui *ui, unsigned screen);
const hcu_fe_op *hcu_menu_ui_screen_ops(const hcu_menu_ui *ui, unsigned screen, unsigned *count);
const uint16_t *hcu_menu_ui_screen_set(const hcu_menu_ui *ui, unsigned screen, unsigned *count);

/* ---- VRAM plan ----
 * Retail frames live in a page pool filled when a screen is entered. A frame occupies `pages` GS pages (128x64 texels of
 * PSMT8 each) and one 256-entry palette slot. A streamed bitmap gets HCU_FE_STREAM_SLOTS slots, each as large as its
 * biggest frame, filled on demand. */
#define HCU_FE_STREAM_SLOTS 4u
#define HCU_FE_MAX_STREAMED 4u

typedef struct hcu_menu_ui_plan {
	unsigned screen;
	uint16_t *page;          /* per frame: first page offset inside the pool, HCU_FE_NONE when not resident */
	uint16_t *clut;          /* per frame: palette slot, HCU_FE_NONE when not resident */
	unsigned pages_used, clut_used;
	unsigned pool_pages, clut_slots;
	struct {
		uint16_t bitmap;     /* streamed bitmap index */
		uint16_t pages;      /* pages per slot */
		uint16_t page[HCU_FE_STREAM_SLOTS];
		uint16_t clut[HCU_FE_STREAM_SLOTS];
		uint16_t frame[HCU_FE_STREAM_SLOTS];   /* frame index resident in the slot, HCU_FE_NONE when empty */
		uint8_t age[HCU_FE_STREAM_SLOTS];
	} stream[HCU_FE_MAX_STREAMED];
	unsigned stream_count;
} hcu_menu_ui_plan;

/* Allocates the per-frame tables once for `ui`. */
int hcu_menu_ui_plan_init(hcu_menu_ui_plan *plan, const hcu_menu_ui *ui, unsigned pool_pages, unsigned clut_slots);
void hcu_menu_ui_plan_free(hcu_menu_ui_plan *plan);
/* Lays out `screen`: its set frames, then stream slots for the streamed bitmaps its ops draw. Returns 0, or -1 when it
 * does not fit the pool or palette slots. */
int hcu_menu_ui_plan_screen(hcu_menu_ui_plan *plan, const hcu_menu_ui *ui, unsigned screen);
/* The same for several screens drawn together (the split-screen panels): the union of their sets and streams. */
int hcu_menu_ui_plan_screens(hcu_menu_ui_plan *plan, const hcu_menu_ui *ui, const unsigned *screens, unsigned count);
/* Picks the stream slot for `frame` (a frame of a streamed bitmap on the plan): returns 1 with *slot set when the frame
 * is already resident, 0 when it was assigned (the least recently used slot) and must be uploaded, -1 on error. */
int hcu_menu_ui_plan_stream_slot(hcu_menu_ui_plan *plan, const hcu_menu_ui *ui, unsigned frame, unsigned *stream,
	unsigned *slot);

/* ---- text layout (host-testable) ---- */
/* Width in canvas pixels of one line of `text` (up to a newline) in `font`. A button token ("%a-button", also b, x, y)
 * counts as one button glyph, HCU_FE_BUTTON_ADVANCE wide. */
#define HCU_FE_BUTTON_ADVANCE 24
/* The glyph cell (0 cross, 1 circle, 2 square, 3 triangle) of the token at `text`, with its length in *consumed; -1 when
 * `text` does not start with one. */
int hcu_menu_ui_button_token(const char *text, unsigned remaining, unsigned *consumed);
unsigned hcu_menu_ui_text_width(const hcu_menu_ui *ui, unsigned font, const char *text, unsigned length);
const hcu_fe_glyph *hcu_menu_ui_glyph(const hcu_menu_ui *ui, unsigned font, unsigned code);

#ifdef _EE
#include <packet2.h>
#include "platform/video.h"

/* GS memory the layer may use, in pages from video->tex_base. */
typedef struct hcu_menu_ui_vram {
	unsigned font_page;      /* font atlases, one after another */
	unsigned font_pages;
	unsigned font_clut_page; /* one page: the shared alpha ramp palette */
	unsigned button_page;    /* the PS2 button glyph atlas (256x16 PSMCT16, 4 pages): cross, circle, square, triangle... */
	unsigned clut_page;      /* palette slots, 8 per page */
	unsigned clut_slots;
	unsigned pool_page;      /* frame pool */
	unsigned pool_pages;
} hcu_menu_ui_vram;

typedef struct hcu_menu_ui_override {
	int hide;                /* skip the op */
	int frame;               /* bitmap ops: frame to show (-1 keeps the op's own choice) */
	int bitmap;              /* bitmap ops: draw bitmap (index + 1) instead of the op's own, 0 keeps it; the screen's
	                          * plan must hold its frames */
	int dx, dy;              /* move the op, canvas pixels */
	int has_text;            /* text ops: replace the string */
	const char *text;
	unsigned text_length;    /* 0: strlen */
	int has_color;
	uint32_t argb;
	int has_bounds;          /* replace the op's rectangle */
	int x0, y0, x1, y1;
	int has_just;
	int just;
} hcu_menu_ui_override;

typedef struct hcu_menu_ui_view {
	int focus;               /* focused row (`item`), -1 for none */
	/* Called for every op before it is drawn; return nonzero when it filled `out` (zeroed, frame = -1 by the caller). */
	int (*hook)(void *user, const hcu_fe_op *op, hcu_menu_ui_override *out);
	void *user;
} hcu_menu_ui_view;

/* Uploads every font atlas and the shared alpha palette. */
int hcu_menu_ui_upload_fonts(const hcu_menu_ui *ui, const hcu_menu_ui_vram *vram, const video_t *video,
	void *dma_storage, size_t dma_bytes);
/* Plans `screen` and uploads its resident frames and palettes. */
int hcu_menu_ui_enter(const hcu_menu_ui *ui, hcu_menu_ui_plan *plan, const hcu_menu_ui_vram *vram,
	const video_t *video, void *dma_storage, size_t dma_bytes, unsigned screen);
int hcu_menu_ui_enter_screens(const hcu_menu_ui *ui, hcu_menu_ui_plan *plan, const hcu_menu_ui_vram *vram,
	const video_t *video, void *dma_storage, size_t dma_bytes, const unsigned *screens, unsigned count);
/* Makes `frame` of a streamed bitmap resident (uploads it when needed). */
int hcu_menu_ui_prefetch(const hcu_menu_ui *ui, hcu_menu_ui_plan *plan, const hcu_menu_ui_vram *vram,
	const video_t *video, void *dma_storage, size_t dma_bytes, unsigned frame);

/* Draws the screen the plan holds. */
void hcu_menu_ui_draw(const hcu_menu_ui *ui, const hcu_menu_ui_plan *plan, const hcu_menu_ui_vram *vram,
	packet2_t *packet, const video_t *video, const hcu_menu_ui_view *view);
/* Draws any screen whose frames the plan holds (a plan of several screens). */
void hcu_menu_ui_draw_screen(const hcu_menu_ui *ui, const hcu_menu_ui_plan *plan, const hcu_menu_ui_vram *vram,
	packet2_t *packet, const video_t *video, unsigned screen, const hcu_menu_ui_view *view);
/* Draws one string (canvas coordinates; `x1` and `y1` bound the box). */
void hcu_menu_ui_draw_text(const hcu_menu_ui *ui, const hcu_menu_ui_vram *vram, packet2_t *packet,
	const video_t *video, unsigned font, const char *text, unsigned length, int x0, int y0, int x1, int y1,
	unsigned just, uint32_t argb);
/* Draws one frame (resident on the plan) stretched over a canvas rectangle. */
void hcu_menu_ui_draw_frame(const hcu_menu_ui *ui, const hcu_menu_ui_plan *plan, const hcu_menu_ui_vram *vram,
	packet2_t *packet, const video_t *video, unsigned frame, int x0, int y0, int x1, int y1);
/* One PS2 button glyph of the atlas (0 cross, 1 circle, 2 square, 3 triangle, 4 start, 5 select, 6 L1, 7 L2, 8 R1, 9 R2,
 * 10 L3, 11 R3, 12 d-pad), HCU_FE_BUTTON_ADVANCE wide, its top left at (x, y) in canvas coordinates. */
void hcu_menu_ui_draw_glyph(const hcu_menu_ui_vram *vram, packet2_t *packet, const video_t *video, unsigned cell, int x,
	int y);
/* Flat translucent rectangle in canvas coordinates. */
void hcu_menu_ui_draw_rect(packet2_t *packet, const video_t *video, int x0, int y0, int x1, int y1, uint32_t argb);
#endif

#endif
